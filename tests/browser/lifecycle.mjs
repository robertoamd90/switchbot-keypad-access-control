// SPDX-License-Identifier: GPL-3.0-only
// Runs the actual embedded HTML against public synthetic APIs in isolated Chrome.
import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const directory=path.dirname(fileURLToPath(import.meta.url));
const profile=await fs.mkdtemp(path.join(os.tmpdir(),'skac-browser-'));
const chromeBinary=process.env.CHROME_BIN||(process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'google-chrome');
const server=spawn('python3',[path.join(directory,'fixture.py')],{stdio:['ignore','pipe','inherit']});
let chrome;
try {
 const webPort=await new Promise((resolve,reject)=>{let data='';server.stdout.on('data',chunk=>{data+=chunk;if(data.includes('\n'))resolve(Number(data.trim()));});server.on('error',reject);server.on('exit',code=>reject(Error('Fixture exited: '+code)));});
 const base=`http://127.0.0.1:${webPort}`;
 chrome=spawn(chromeBinary,['--headless=new','--remote-debugging-port=0','--user-data-dir='+profile,'--no-first-run','--no-default-browser-check','about:blank'],{stdio:'ignore'});
 let chromeError;chrome.on('error',error=>{chromeError=error;});
 let port;
 for(let i=0;i<100;i++){if(chromeError)throw chromeError;try{port=(await fs.readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{await new Promise(resolve=>setTimeout(resolve,100));}}
 if(!port)throw Error('Chrome debugging endpoint unavailable; set CHROME_BIN.');
const target=await (await fetch(`http://127.0.0.1:${port}/json/new?${base}/`,{method:'PUT'})).json();
const ws=new WebSocket(target.webSocketDebuggerUrl);await new Promise((r,j)=>{ws.onopen=r;ws.onerror=j;});
let next=0;const pending=new Map(),exceptions=[];
ws.onmessage=event=>{const data=JSON.parse(event.data);if(data.method==='Runtime.exceptionThrown')exceptions.push(data.params.exceptionDetails.text);if(data.id){const [r,j]=pending.get(data.id);pending.delete(data.id);data.error?j(Error(JSON.stringify(data.error))):r(data.result);}};
function call(method,params={}){return new Promise((r,j)=>{const id=++next;pending.set(id,[r,j]);ws.send(JSON.stringify({id,method,params}));});}
async function evaluate(expression){const data=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(data.exceptionDetails)throw Error(JSON.stringify(data.exceptionDetails));return data.result.value;}
async function until(expression){for(let i=0;i<150;i++){if(await evaluate(expression))return;await new Promise(r=>setTimeout(r,30));}throw Error('Timed out: '+expression);}


await call('Runtime.enable');await call('Page.enable');
await until(`accessSnapshot?.credentials?.length===2`);
await evaluate(`showTab('keypad/C0%3A00%3A00%3A00%3A00%3A01')`);
await until(`document.querySelectorAll('#credential-list [data-credential]').length===1`);
assert.equal(await evaluate(`document.querySelector('#device-title').textContent`),'Outside');
await evaluate(`globalThis.firstRow=document.querySelector('#credential-list [data-credential]');firstRow.click();document.querySelector('#credential-form').elements.name.value='Unsaved name';document.querySelector('#credential-form').dispatchEvent(new Event('input'));`);
await evaluate(`refreshAccess()`);
assert.equal(await evaluate(`document.querySelector('#credential-list [data-credential]')===firstRow`),true);
assert.equal(await evaluate(`document.querySelector('#credential-form').elements.name.value`),'Unsaved name');
await evaluate(`credentialDirty=false;showTab('history');refreshHistory()`);
await until(`document.querySelectorAll('#persistent-history .event-block').length===8`);
assert.match(await evaluate(`document.querySelector('#persistent-history').textContent`),/MQTT queued \(unconfirmed\)/);
await evaluate(`document.querySelector('#tab-history [data-history-next]').click()`);
await until(`document.querySelector('#persistent-history').textContent.includes('At event 8')`);
assert.equal(await evaluate(`document.querySelector('#tab-history [data-history-prev]').disabled`),false);
await evaluate(`document.querySelector('#tab-history [data-history-prev]').click()`);
await until(`document.querySelector('#persistent-history').textContent.includes('At event 0')`);
await evaluate(`showTab('hardware')`);
await until(`document.querySelector('#template-text').value.includes('Public board A')`);
await evaluate(`document.querySelector('#template-text').value+=' ';document.querySelector('#template-text').dispatchEvent(new Event('input'));refreshAccess()`);
assert.equal(await evaluate(`document.querySelector('#template-text').value.endsWith(' ')`),true);
await evaluate(`templateDirty=false;showTab('actions');openAction(null);document.querySelector('#action-form').elements.name.value='Disabled test action';document.querySelector('#action-form').elements.enabled.checked=false;document.querySelector('#action-form').requestSubmit()`);
await until(`accessSnapshot.actions.some(action=>action.name==='Disabled test action')`);
const state=await(await fetch(base+'/test/state')).json();assert.equal(state.posts.findLast(p=>p.path==='/api/access'&&p.data.op==='action').data.enabled,false);
for(const width of [320,390,1280]){await call('Emulation.setDeviceMetricsOverride',{width,height:844,deviceScaleFactor:1,mobile:width<600});for(const tab of ['hardware','actions','history']){await evaluate(`showTab('${tab}')`);assert.equal(await evaluate(`document.documentElement.scrollWidth<=innerWidth`),true);}}
await evaluate(`showTab('mqtt');refreshVisible()`);await until(`document.querySelector('#mqtt-delivery').textContent.includes('3 queued')`);assert.match(await evaluate(`document.querySelector('#mqtt-delivery').textContent`),/1 submitted \(unconfirmed\).*1 dropped/);
assert.deepEqual(exceptions,[]);console.log('PASS streamed profile, stable credential rows, unsaved form, history paging/outcomes, board draft, disabled action save, mobile layouts');
await call('Browser.close');ws.close();

} finally {
 chrome?.kill();server.kill();
 await new Promise(resolve=>setTimeout(resolve,200));
 await fs.rm(profile,{recursive:true,force:true});
}
