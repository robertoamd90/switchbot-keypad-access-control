// SPDX-License-Identifier: GPL-3.0-only
// Exercises the NFC diagnostic UI against the loopback-only public fixture.
import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const directory=path.dirname(fileURLToPath(import.meta.url));
const profile=await fs.mkdtemp(path.join(os.tmpdir(),'skac-nfc-browser-'));
const chromeBinary=process.env.CHROME_BIN||(process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'google-chrome');
const server=spawn('python3',[path.join(directory,'fixture.py')],{stdio:['ignore','pipe','inherit']});
let chrome;
try {
 const webPort=await new Promise((resolve,reject)=>{let data='';server.stdout.on('data',chunk=>{data+=chunk;if(data.includes('\n'))resolve(Number(data.trim()));});server.on('error',reject);server.on('exit',code=>reject(Error('Fixture exited: '+code)));});
 const base=`http://127.0.0.1:${webPort}`;
 chrome=spawn(chromeBinary,['--headless=new','--remote-debugging-port=0','--user-data-dir='+profile,'--no-first-run','--no-default-browser-check','about:blank'],{stdio:'ignore'});
 let chromeError;chrome.on('error',error=>{chromeError=error;});let port;
 for(let i=0;i<100;i++){if(chromeError)throw chromeError;try{port=(await fs.readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{await new Promise(resolve=>setTimeout(resolve,100));}}
 if(!port)throw Error('Chrome debugging endpoint unavailable; set CHROME_BIN.');
 const target=await (await fetch(`http://127.0.0.1:${port}/json/new?${base}/#keypad/C0%3A00%3A00%3A00%3A00%3A01`,{method:'PUT'})).json();
 const ws=new WebSocket(target.webSocketDebuggerUrl);await new Promise((resolve,reject)=>{ws.onopen=resolve;ws.onerror=reject;});
 let next=0;const pending=new Map(),exceptions=[];
 ws.onmessage=event=>{const data=JSON.parse(event.data);if(data.method==='Runtime.exceptionThrown')exceptions.push(data.params.exceptionDetails.text);if(data.id&&pending.has(data.id)){const [resolve,reject]=pending.get(data.id);pending.delete(data.id);data.error?reject(Error(JSON.stringify(data.error))):resolve(data.result);}};
 function call(method,params={}){return new Promise((resolve,reject)=>{const id=++next,timer=setTimeout(()=>{pending.delete(id);reject(Error('Browser command timed out: '+method));},10000);pending.set(id,[value=>{clearTimeout(timer);resolve(value);},error=>{clearTimeout(timer);reject(error);}]);ws.send(JSON.stringify({id,method,params}));});}
 async function evaluate(expression){const data=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(data.exceptionDetails)throw Error(JSON.stringify(data.exceptionDetails));return data.result.value;}
 async function until(expression){for(let i=0;i<200;i++){if(await evaluate(expression))return;await new Promise(resolve=>setTimeout(resolve,30));}throw Error('Timed out: '+expression);}
 await call('Runtime.enable');await call('Page.enable');await call('Page.navigate',{url:base+'/#keypad/C0%3A00%3A00%3A00%3A00%3A01'});
 await until(`typeof accessSnapshot!=='undefined'&&document.querySelector('#nfc-scan-button')&&!document.querySelector('#nfc-scan-button').disabled`);
 await evaluate(`window.confirm=()=>true`);
 assert.match(await evaluate(`document.querySelector('#nfc-scan-card').textContent`),/read-only requests.*Card contents are never retrieved/s);

 // The selected device and current pairing generation are sent automatically.
 await evaluate(`document.querySelector('#nfc-scan-button').click()`);
 await until(`fetch('/test/state').then(r=>r.json()).then(s=>s.posts.some(p=>p.path==='/api/keypad/nfc-scan'))`);
 const request=(await(await fetch(base+'/test/state')).json()).posts.find(p=>p.path==='/api/keypad/nfc-scan');
 assert.deepEqual(request.data,{device_id:'C0:00:00:00:00:01',generation:1});
 await until(`document.querySelector('#nfc-scan-button').disabled&&document.querySelector('#nfc-scan-progress').textContent.includes('0 of 100')`);
 assert.deepEqual(await evaluate(`[document.querySelector('#nfc-scan-meter').hidden,document.querySelector('#nfc-scan-meter').value]`),[false,0]);

 const completed={device_id:'C0:00:00:00:00:01',generation:1,running:false,result:'PASS',error:'',connected:true,session_open:true,verified_replies:100,verification_failures:0,last_status:1,scanned:100,total:100,occupied:[2,9],empty_count:98,elapsed_ms:8450,free_heap:42000,largest_free_block:24000,minimum_free_heap:38000,scan_min_free_heap:40000};
 await evaluate(`api('/test/control',{nfc_scan:${JSON.stringify(completed)}}).then(refreshKeypad)`);
 await until(`document.querySelector('#nfc-scan-results').textContent.includes('PASS')`);
 const result=await evaluate(`document.querySelector('#nfc-scan-results').textContent`);
 for(const value of ['Connected','Open','100 verified · 0 failed','Device response status1','2, 9','98','8450 ms','42000 B','24000 B','38000 B','40000 B'])assert.ok(result.includes(value),'Missing NFC result field: '+value);

 // Fail and timeout remain distinct conclusions; neither treats timeout as rejection.
 const rejected={...completed,result:'FAIL',error:'Keypad returned an explicit rejection status.',last_status:2};
 await evaluate(`api('/test/control',{nfc_scan:${JSON.stringify(rejected)}}).then(refreshKeypad)`);
 await until(`document.querySelector('#nfc-scan-results').textContent.includes('FAIL')`);
 assert.match(await evaluate(`document.querySelector('#nfc-scan-results').textContent`),/explicit rejection status/);
 const timeout={...completed,result:'INCONCLUSIVE',error:'Timed out waiting for a device response.',connected:false,session_open:false,verified_replies:0,verification_failures:0,last_status:null,scanned:3,occupied:[],empty_count:0};
 await evaluate(`api('/test/control',{nfc_scan:${JSON.stringify(timeout)}}).then(refreshKeypad)`);
 await until(`document.querySelector('#nfc-scan-results').textContent.includes('INCONCLUSIVE')`);
 assert.match(await evaluate(`document.querySelector('#nfc-scan-results').textContent`),/timeout does not show that the keypad rejected/);

 // Reproduce the maintainer's pre-query failure with explicit public framing metadata.
 const openingError={...timeout,scanned:0,last_status:2,session_reply_status:2,session_reply_length:1,session_reply_mode:null,error:'Unexpected session reply: 1 bytes, status 2; NFC query not sent for slot 0'};
 await evaluate(`api('/test/control',{nfc_scan:${JSON.stringify(openingError)}}).then(refreshKeypad)`);
 await until(`document.querySelector('#nfc-scan-results').textContent.includes('Session response length1 bytes')`);
 const openingText=await evaluate(`document.querySelector('#nfc-scan-results').textContent`);
 assert.ok(openingText.includes('Session response status (unverified)2'));
 assert.ok(openingText.includes('Session mode (unverified)Not available'));
 assert.ok(openingText.includes('NFC query not sent'));

 // Mismatched device or generation results are ignored on the selected page.
 for(const stale of [{...completed,device_id:'C0:00:00:00:00:02',running:true,result:'STALE OTHER DEVICE'}, {...completed,generation:99,result:'STALE GENERATION'}]){
  await evaluate(`api('/test/control',{nfc_scan:${JSON.stringify(stale)}}).then(refreshKeypad)`);
  await until(`document.querySelector('#nfc-scan-progress').textContent.startsWith('${stale.running?'NFC scan in progress':'Ready to scan'}')`);
  assert.equal(await evaluate(`document.querySelector('#nfc-scan-results').textContent`),'');
  assert.equal(await evaluate(`document.querySelector('#nfc-scan-button').disabled`),!!stale.running);
 }

 // Error text is rendered as text and failed requests stay inline.
 const escaped={...completed,error:'<img src=x onerror=alert(1)>',result:'FAIL'};
 await evaluate(`api('/test/control',{nfc_scan:${JSON.stringify(escaped)}}).then(refreshKeypad)`);
 await until(`document.querySelector('#nfc-scan-results').textContent.includes('<img src=x')`);
 assert.equal(await evaluate(`document.querySelector('#nfc-scan-results img')===null`),true);
 await evaluate(`(async()=>{await api('/test/control',{nfc_reject:true});document.querySelector('#nfc-scan-button').click()})()`);
 await until(`document.querySelector('#nfc-scan-progress').textContent==='Synthetic NFC diagnostic request failed.'`);
 assert.equal(await evaluate(`document.querySelector('#nfc-scan-results').textContent`),'');
 assert.deepEqual(exceptions,[]);
 console.log('PASS NFC diagnostic target/generation, busy progress, occupancy results, metrics, PASS/FAIL/INCONCLUSIVE, stale result filtering, escaped response text and inline request errors');
 await call('Browser.close');ws.close();
} finally {
 chrome?.kill();server.kill();await new Promise(resolve=>setTimeout(resolve,200));await fs.rm(profile,{recursive:true,force:true});
}
