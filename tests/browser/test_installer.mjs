// SPDX-License-Identifier: GPL-3.0-only
// Verify a private installer candidate over loopback; never flashes a controller.
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import {EventEmitter, on} from 'node:events';
import fs from 'node:fs/promises';
import {spawn} from 'node:child_process';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';

const bundle=path.resolve(process.argv[2]||'');
if(!process.argv[2]||process.argv.slice(3).some(arg=>arg!=='--offline'))throw Error('Usage: node tests/browser/test_installer.mjs <bundle-dir> [--offline]');
const offline=process.argv.includes('--offline');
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
function startChrome(){
 const child=spawn(chromeBinary,[
  '--headless=new','--remote-debugging-pipe','--user-data-dir='+profile,
  '--no-first-run','--no-default-browser-check','about:blank'
 ],{stdio:['ignore','ignore','pipe','pipe','pipe']});
 const stopped=new Promise(resolve=>child.once('close',resolve));
 const events=new EventEmitter();
 const pending=new Map();
 let stderr='',frame='',failure,nextId=0;
 const diagnostic=message=>Error(`${message} (${chromeBinary})${stderr.trim()?'\n'+stderr.trim():''}`);
 const stop=message=>{
  failure??=diagnostic(message);
  for(const request of pending.values())request.reject(failure);
 };
 child.stderr.setEncoding('utf8').on('data',data=>{stderr=(stderr+data).slice(-4096);});
 child.once('error',error=>stop(`Could not launch Chrome: ${error.message}`));
 child.once('close',(code,signal)=>stop(`Chrome exited: ${signal||code}`));
 const input=child.stdio[3],output=child.stdio[4];
 for(const pipe of [input,output]){
  pipe.on('error',error=>stop(`Chrome DevTools pipe failed: ${error.message}`));
 }
 output.setEncoding('utf8').on('data',data=>{
  frame+=data;
  for(let end;(end=frame.indexOf('\0'))!==-1;){
   const message=JSON.parse(frame.slice(0,end));
   frame=frame.slice(end+1);
   const request=pending.get(message.id);
   if(request){
    if(message.error)request.reject(Error(JSON.stringify(message.error)));
    else request.resolve(message.result);
   }else if(message.method){
    events.emit(message.method,message.params,message.sessionId);
   }
  }
 });
 function call(method,params={},sessionId,timeout=10000){
  if(failure)return Promise.reject(failure);
  const id=++nextId;
  return new Promise((resolve,reject)=>{
   const finish=callback=>value=>{clearTimeout(timer);pending.delete(id);callback(value);};
   const timer=setTimeout(()=>pending.get(id).reject(diagnostic(`Chrome command timed out: ${method}`)),timeout);
   pending.set(id,{resolve:finish(resolve),reject:finish(reject)});
   input.write(JSON.stringify({id,method,params,sessionId})+'\0');
  });
 }
 return {call,events,close:async()=>{child.kill();await stopped;}};
}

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

 chrome=startChrome();
 // Allow for a cold process start. Later commands use the shorter RPC deadline.
 await chrome.call('Browser.getVersion',{},undefined,30000);
 const {targetId}=await chrome.call('Target.createTarget',{url:'about:blank'});
 const {sessionId}=await chrome.call('Target.attachToTarget',{targetId,flatten:true});
 const call=(method,params,timeout)=>chrome.call(method,params,sessionId,timeout);
 const evaluate=async (expression,timeout)=>{
  const result=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true},timeout);
  if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));
  return result.result.value;
 };
 await call('Runtime.enable');await call('Page.enable');
 await call('Page.setLifecycleEventsEnabled',{enabled:true});
 async function navigate(url){
  // Subscribe before navigating so an early event is queued with its loader ID.
  const lifecycle=on(chrome.events,'Page.lifecycleEvent',{signal:AbortSignal.timeout(10000)});
  try{
   const {frameId,loaderId,errorText}=await call('Page.navigate',{url});
   assert.ok(loaderId&&!errorText,`Navigation failed for ${url}: ${errorText||'no document loader'}`);
   for await(const [event,session] of lifecycle){
    if(session===sessionId&&event.frameId===frameId&&
       event.loaderId===loaderId&&event.name==='DOMContentLoaded')return;
   }
  }catch(error){
   if(error.name==='AbortError')throw Error(`Timed out waiting for DOMContentLoaded at ${url}`,{cause:error});
   throw error;
  }finally{await lifecycle.return();}
 }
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
 assert.match(await evaluate(`document.body.innerText`),/edit or copy the schema-4 SKAC JSON board template/);
 assert.equal(await evaluate(`document.querySelectorAll('select').length`),0,'installer must not ask for a board selection');
 assert.equal(await evaluate(`document.querySelectorAll('#ota-downloads a').length`),2,'both chip-specific OTA images should be linked');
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
