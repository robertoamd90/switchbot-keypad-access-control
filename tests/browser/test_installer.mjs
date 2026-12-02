// SPDX-License-Identifier: GPL-3.0-only
// Verify a private installer candidate over loopback; never flashes a controller.
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs/promises';
import {spawn} from 'node:child_process';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

const bundle=path.resolve(process.argv[2]||'');
if(!process.argv[2]||process.argv.slice(3).some(arg=>arg!=='--offline'))throw Error('Usage: node tests/browser/test_installer.mjs <bundle-dir> [--offline]');
const offline=process.argv.includes('--offline');
const directory=path.dirname(fileURLToPath(import.meta.url));
const profile=await fs.mkdtemp(path.join(os.tmpdir(),'skac-installer-'));
const chromeBinary=process.env.CHROME_BIN||(process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'google-chrome');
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
await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve);});
const base=`http://127.0.0.1:${server.address().port}`;
let chrome;
try{
 const required=['index.html','manifest.json','styles.css','app.js','build-metadata.json','sha256.json','RELEASE_NOTES.md'];
 for(const name of required)await fs.access(path.join(bundle,name));
 const manifest=JSON.parse(await fs.readFile(path.join(bundle,'manifest.json'),'utf8'));
 const metadata=JSON.parse(await fs.readFile(path.join(bundle,'build-metadata.json'),'utf8'));
 const checksums=JSON.parse(await fs.readFile(path.join(bundle,'sha256.json'),'utf8'));
 assert.ok(typeof metadata.source_commit==='string'&&metadata.source_commit.length>=7,'candidate source_commit is missing');
 assert.equal(metadata.version,manifest.version,'candidate and manifest versions differ');
 assert.equal(metadata.layout,'4m-dev-v2','unexpected candidate layout');
 assert.deepEqual(Object.keys(metadata.targets).sort(),['esp32','esp32c3']);
 assert.equal(manifest.builds.length,2,'expected ESP32 and ESP32-C3 builds');
 assert.deepEqual(manifest.builds.map(build=>build.chipFamily).sort(),['ESP32','ESP32-C3']);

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

 const expectedTargets=new Map([['esp32','ESP32'],['esp32c3','ESP32-C3']]);
 for(const build of manifest.builds){
  const target=[...expectedTargets].find(([,family])=>family===build.chipFamily)?.[0];
  assert.ok(target,`unexpected manifest chip family: ${build.chipFamily}`);
  assert.equal(build.parts.length,4,`${target} needs four fresh-install flash parts`);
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

 chrome=spawn(chromeBinary,['--headless=new','--remote-debugging-port=0','--user-data-dir='+profile,'--no-first-run','--no-default-browser-check','about:blank'],{stdio:'ignore'});
 let chromeError;chrome.on('error',error=>{chromeError=error;});
 let port;
 for(let i=0;i<100;i++){if(chromeError)throw chromeError;try{port=(await fs.readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{await new Promise(resolve=>setTimeout(resolve,100));}}
 if(!port)throw Error('Chrome debugging endpoint unavailable; set CHROME_BIN.');
 const target=await (await fetch(`http://127.0.0.1:${port}/json/new?${base}/`,{method:'PUT'})).json();
 const ws=new WebSocket(target.webSocketDebuggerUrl);
 await new Promise((resolve,reject)=>{ws.onopen=resolve;ws.onerror=reject;});
 let next=0;const pending=new Map();
 ws.onmessage=event=>{const data=JSON.parse(event.data);if(data.id&&pending.has(data.id)){const [resolve,reject]=pending.get(data.id);pending.delete(data.id);data.error?reject(Error(JSON.stringify(data.error))):resolve(data.result);}};
 const call=(method,params={})=>new Promise((resolve,reject)=>{const id=++next,timer=setTimeout(()=>{pending.delete(id);reject(Error('Browser command timed out: '+method));},10000);pending.set(id,[value=>{clearTimeout(timer);resolve(value);},error=>{clearTimeout(timer);reject(error);}]);ws.send(JSON.stringify({id,method,params}));});
 const evaluate=async expression=>{const result=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));return result.result.value;};
 const until=async expression=>{for(let i=0;i<150;i++){if(await evaluate(expression))return;await new Promise(resolve=>setTimeout(resolve,30));}throw Error('Timed out: '+expression);};
 await call('Runtime.enable');await call('Page.enable');
 if(offline){await call('Network.enable');await call('Network.setBlockedURLs',{urls:['https://unpkg.com/esp-web-tools@10.5.2/*']});}
 const injection=async serial=>{
  const source=`Object.defineProperty(Navigator.prototype,'serial',{configurable:true,get:()=>${serial}});${offline?'const nativeSetTimeout=window.setTimeout.bind(window);window.setTimeout=(callback,delay,...args)=>nativeSetTimeout(callback,delay===12000?100:delay,...args);':''}`;
  return call('Page.addScriptToEvaluateOnNewDocument',{source});
 };
 let injected=await injection('({})');
 await call('Page.navigate',{url:base+'/'});
 // Page.navigate can return before the new document has parsed the status node.
 await until(`document.querySelector('#installer-status')?.dataset.state==='ready'`);
 assert.match(await evaluate(`document.querySelector('#installer-status').textContent`),/Fresh install ready/);
 if(offline){
  await until(`document.querySelector('#installer-status')?.textContent.includes('Installer component could not load')`);
 }else{
  await until(`customElements.get('esp-web-install-button')`);
  assert.equal(await evaluate(`!!customElements.get('esp-web-install-button')`),true,'pinned installer component did not register');
 }
 assert.match(await evaluate(`document.body.innerText`),/4 MB flash.*4m-dev-v2/s);
 assert.match(await evaluate(`document.body.innerText`),/System → Firmware/);
 assert.match(await evaluate(`document.body.innerText`),/edit or copy the schema-4 SKAC JSON board template/);
 assert.equal(await evaluate(`document.querySelectorAll('select').length`),0,'installer must not ask for a board selection');
 assert.equal(await evaluate(`document.querySelectorAll('#ota-downloads a').length`),2,'both chip-specific OTA images should be linked');
 assert.match(await evaluate(`document.querySelector('[slot="not-allowed"]').textContent`),/HTTPS or localhost/);
 assert.match(await evaluate(`document.querySelector('[slot="unsupported"]').textContent`),/Web Serial/);

 await call('Page.removeScriptToEvaluateOnNewDocument',{identifier:injected.identifier});
 injected=await injection('undefined');
 await call('Page.navigate',{url:base+'/'});
 await until(`document.querySelector('#installer-status')?.dataset.state==='unsupported'`);
 assert.match(await evaluate(`document.querySelector('#installer-status').textContent`),/unavailable in this browser/i);
 await call('Page.navigate',{url:base+'/missing/'});
 await until(`document.querySelector('#installer-status')?.dataset.state==='error'`);
 assert.equal(await evaluate(`document.querySelector('#installer-status').textContent`),'Firmware bundle is missing. Generate the installer from completed builds.');
 ws.close();
 console.log(`PASS installer candidate metadata, ${Object.keys(checksums).length} checksummed package files, manifest downloads, OTA downloads and browser fallback states${offline?' (CDN blocked)':''}`);
}finally{
 if(chrome)chrome.kill();
 await new Promise(resolve=>server.close(resolve));
 await fs.rm(profile,{recursive:true,force:true});
}
