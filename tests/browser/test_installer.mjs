// SPDX-License-Identifier: GPL-3.0-only
// Verify a private installer candidate over loopback; never flashes a controller.
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs/promises';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {startChrome} from './chrome.mjs';

const bundle=path.resolve(process.argv[2]||'');
if(!process.argv[2]||process.argv.slice(3).some(arg=>!['--offline','--qualification'].includes(arg)))throw Error('Usage: node tests/browser/test_installer.mjs <bundle-dir> [--offline] [--qualification]');
const offline=process.argv.includes('--offline');
const qualification=process.argv.includes('--qualification');
const expectedTargets=new Map([['esp32',['ESP32',0x1000]],['esp32c3',['ESP32-C3',0x0]]]);
const qualificationTargets=new Map([['esp32s3',['ESP32-S3',0x0]],['esp32c6',['ESP32-C6',0x0]],['esp32c5',['ESP32-C5',0x2000]]]);
if(qualification)for(const [target,profile] of qualificationTargets)expectedTargets.set(target,profile);
const profile=await fs.mkdtemp(path.join(os.tmpdir(),'skac-installer-'));
const mime={'.html':'text/html; charset=utf-8','.js':'text/javascript; charset=utf-8','.css':'text/css; charset=utf-8','.json':'application/json','.bin':'application/octet-stream','.md':'text/markdown; charset=utf-8'};
const server=http.createServer(async(req,res)=>{
 try{
  let pathname=new URL(req.url,'http://127.0.0.1').pathname;
  const missing=pathname.startsWith('/missing/');
  if(missing)pathname=pathname.slice('/missing'.length);
  const relative=decodeURIComponent(pathname).replace(/^\/+/, '')||'index.html';
  if(relative.split('/').includes('..')||(missing&&relative==='manifest.json')){res.writeHead(404);res.end('Not found');return;}
  const file=path.join(bundle,relative);
  const body=await fs.readFile(file);
  res.writeHead(200,{'Content-Type':mime[path.extname(file)]||'application/octet-stream','Cache-Control':'no-store'});res.end(body);
 }catch{res.writeHead(404);res.end('Not found');}
});

let chrome;
try{
 await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve);});
 const base=`http://127.0.0.1:${server.address().port}`;
 const required=['index.html','manifest.json','styles.css','app.js','build-metadata.json','sha256.json','RELEASE_NOTES.md'];
 for(const name of required)await fs.access(path.join(bundle,name));
 const manifest=JSON.parse(await fs.readFile(path.join(bundle,'manifest.json'),'utf8'));
 const metadata=JSON.parse(await fs.readFile(path.join(bundle,'build-metadata.json'),'utf8'));
 const checksums=JSON.parse(await fs.readFile(path.join(bundle,'sha256.json'),'utf8'));
 assert.ok(typeof metadata.source_commit==='string'&&metadata.source_commit.length>=7,'candidate source_commit is missing');
 assert.equal(metadata.version,manifest.version,'candidate and manifest versions differ');
 assert.equal(metadata.layout,'4m-dev-v2','unexpected candidate layout');
 const expectedFamilies=[...expectedTargets.values()].map(([family])=>family);
 assert.deepEqual(Object.keys(metadata.targets).sort(),[...expectedTargets.keys()].sort());
 assert.equal(manifest.builds.length,expectedTargets.size,'unexpected number of target builds');
 assert.deepEqual(manifest.builds.map(build=>build.chipFamily).sort(),expectedFamilies.sort());
 assert.deepEqual(metadata.qualification_only??[],qualification?[...qualificationTargets.keys()]:[]);

 const files=[];
 async function walk(dir,relative=''){
  for(const entry of await fs.readdir(dir,{withFileTypes:true})){
   const rel=path.posix.join(relative,entry.name);
   if(entry.isDirectory())await walk(path.join(dir,entry.name),rel);
   else files.push(rel);
  }
 }
 await walk(bundle);
 assert.ok(Object.hasOwn(checksums,'manifest.json'),'manifest.json is not covered by sha256.json');
 for(const file of files){
  if(file==='sha256.json')continue;
  assert.ok(Object.hasOwn(checksums,file),`sha256.json does not cover ${file}`);
 }
 for(const [relative,digest] of Object.entries(checksums)){
  assert.ok(!path.posix.isAbsolute(relative)&&!relative.split('/').includes('..'),`unsafe checksum path: ${relative}`);
  assert.match(digest,/^[0-9a-f]{64}$/i,`invalid SHA-256 for ${relative}`);
  const response=await fetch(`${base}/${relative}`);
  assert.equal(response.status,200,`${relative} did not return HTTP 200`);
  const actual=crypto.createHash('sha256').update(Buffer.from(await response.arrayBuffer())).digest('hex');
  assert.equal(actual,digest.toLowerCase(),`SHA-256 mismatch for ${relative}`);
 }

 for(const build of manifest.builds){
  const expected=[...expectedTargets].find(([, [family]])=>family===build.chipFamily);
  assert.ok(expected,`unexpected manifest chip family: ${build.chipFamily}`);
  const [target,[,bootOffset]]=expected;
  assert.equal(build.serialType,undefined,`${target} must allow the default Web Serial selection`);
  assert.equal(build.parts.length,1,`${target} installs one full image`);
  assert.equal(build.parts[0].offset,0,`${target} full image starts at 0x0`);
  assert.equal(build.parts[0].path,metadata.targets[target]?.full_image,`${target} manifest uses the full image`);
  const full=Buffer.from(await (await fetch(`${base}/${build.parts[0].path}`)).arrayBuffer());
  assert.equal(full[bootOffset],0xE9,`${target} bootloader at ${bootOffset}`);
  assert.ok(full.subarray(0x9000,0x30000).every(byte=>byte===0xFF),`${target} full image erases settings`);
  for(const part of build.parts){
   assert.equal(typeof part.path,'string');
   const response=await fetch(`${base}/${part.path}`);
   assert.equal(response.status,200,`manifest part ${part.path} did not return HTTP 200`);
   assert.ok(Object.hasOwn(checksums,part.path),`manifest part ${part.path} has no checksum`);
  }
  const ota=metadata.targets[target]?.ota_image;
  assert.ok(typeof ota==='string'&&ota.startsWith('ota/')&&ota.endsWith('.bin'),`${target} OTA image path is missing or unclear`);
  assert.ok(Object.hasOwn(checksums,ota),`${target} OTA image is not checksummed`);
  assert.equal(typeof metadata.targets[target].app_elf_sha256,'string',`${target} app ELF digest is missing`);
 }

 chrome=startChrome(profile);
 const {call,evaluate,navigate}=await chrome.page();
 function waitForStatus(state,text='',timeout){
  return evaluate(`new Promise(resolve=>{
   const status=document.querySelector('#installer-status');
   if(!status)throw Error('Installer status element missing after DOMContentLoaded');
   const observer=new MutationObserver(check);
   function check(){
    if(status.dataset.state===${JSON.stringify(state)}&&status.textContent.includes(${JSON.stringify(text)})){
     observer.disconnect();
     resolve(status.textContent);
    }
   }
   observer.observe(status,{attributes:true,childList:true,subtree:true,characterData:true});
   check();
  })`,timeout);
 }
 if(offline){await call('Network.enable');await call('Network.setBlockedURLs',{urls:['https://unpkg.com/esp-web-tools@10.5.2/*']});}
 const injection=serial=>{
  const source=`Object.defineProperty(Navigator.prototype,'serial',{configurable:true,get:()=>${serial}});`;
  return call('Page.addScriptToEvaluateOnNewDocument',{source});
 };
 const injected=await injection('({})');
 await navigate(base+'/');
 assert.match(await waitForStatus('ready'),/Fresh install ready/);
 if(offline){
  // Observe the actual fallback after the installer's own 12-second deadline.
  await waitForStatus('ready','Installer component could not load',15000);
 }else{
  await evaluate(`customElements.whenDefined('esp-web-install-button').then(()=>true)`);
  assert.equal(await evaluate(`!!customElements.get('esp-web-install-button')`),true,'pinned installer component did not register');
 }
 assert.match(await evaluate(`document.body.innerText`),/4 MB flash.*4m-dev-v2/s);
 assert.match(await evaluate(`document.body.innerText`),/System → Firmware/);
 assert.match(await evaluate(`document.body.innerText`),/erases saved settings, including Wi-Fi/);
 assert.doesNotMatch(await evaluate(`document.body.innerText`),/private|candidate|qualification/i,'installer copy must be product language');
 assert.match(await evaluate(`document.body.innerText`),/edit or copy the schema-4 SKAC JSON board template/);
 assert.equal(await evaluate(`document.querySelectorAll('select').length`),0,'installer must not ask for a board selection');
 assert.equal(await evaluate(`document.querySelectorAll('#ota-downloads a').length`),expectedTargets.size,'every chip-specific OTA image should be linked');
 assert.deepEqual(await evaluate(`[...document.querySelectorAll('#ota-downloads a')].map(a=>a.getAttribute('href'))`),
  Object.values(metadata.targets).map(target=>target.ota_image));
 assert.equal(await evaluate(`document.querySelector('#qualification-notice')?.hidden===false`),qualification);
 if(qualification){
  assert.match(await evaluate(`document.querySelector('#qualification-notice').innerText`),/ESP32-S3, ESP32-C6 and ESP32-C5 are built and image-checked, but have not run with a keypad yet\./);
  assert.deepEqual(await evaluate(`[...document.querySelectorAll('#ota-downloads a')].map(a=>a.textContent).filter(text=>text.endsWith('(not yet tested on hardware)'))`),
   [...qualificationTargets.keys()].map(target=>target+' application-only image (not yet tested on hardware)'));
 }
 assert.match(await evaluate(`document.querySelector('[slot="not-allowed"]').textContent`),/HTTPS or localhost/);
 assert.match(await evaluate(`document.querySelector('[slot="unsupported"]').textContent`),/Web Serial/);

 await call('Page.removeScriptToEvaluateOnNewDocument',{identifier:injected.identifier});
 await injection('undefined');
 await navigate(base+'/');
 assert.match(await waitForStatus('unsupported'),/unavailable in this browser/i);
 await navigate(base+'/missing/');
 assert.equal(await waitForStatus('error'),'Firmware bundle is missing. Generate the installer from completed builds.');
 console.log(`PASS installer candidate metadata, ${Object.keys(checksums).length} checksummed package files, manifest downloads, OTA downloads and browser fallback states${offline?' (CDN blocked)':''}`);
}finally{
 if(chrome)await chrome.close();
 if(server.listening)await new Promise(resolve=>server.close(resolve));
 await fs.rm(profile,{recursive:true,force:true});
}
