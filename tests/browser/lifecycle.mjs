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
ws.onmessage=event=>{const data=JSON.parse(event.data);if(data.method==='Runtime.exceptionThrown')exceptions.push(data.params.exceptionDetails.text);if(data.id&&pending.has(data.id)){const [r,j]=pending.get(data.id);pending.delete(data.id);data.error?j(Error(JSON.stringify(data.error))):r(data.result);}};
function call(method,params={}){return new Promise((r,j)=>{const id=++next,timer=setTimeout(()=>{pending.delete(id);j(Error('Browser command timed out: '+method));},10000);pending.set(id,[value=>{clearTimeout(timer);r(value);},error=>{clearTimeout(timer);j(error);}]);ws.send(JSON.stringify({id,method,params}));});}
async function evaluate(expression){const data=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(data.exceptionDetails)throw Error(JSON.stringify(data.exceptionDetails));return data.result.value;}
async function until(expression){for(let i=0;i<150;i++){if(await evaluate(expression))return;await new Promise(r=>setTimeout(r,30));}throw Error('Timed out: '+expression);}


await call('Runtime.enable');await call('Page.enable');await call('Page.navigate',{url:base+'/#hardware'});
await until(`typeof accessSnapshot!=='undefined'&&accessSnapshot?.credentials?.length===2`);await evaluate(`window.confirm=()=>true`);
assert.equal(await evaluate(`document.querySelector('#peripheral-form')===null&&document.querySelector('#output-form')===null`),true);
await until(`document.querySelector('#output-status-list').textContent.includes('Logical OFF')`);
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
// Board-owned roles have one configuration surface; Apply preserves the JSON.
await evaluate(`{showTab('hardware');loadHardwareTemplate();const t=JSON.parse(document.querySelector('#template-text').value);t.led={gpio:10,active_low:true};t.button=null;document.querySelector('#template-text').value=JSON.stringify(t);document.querySelector('#template-text').dispatchEvent(new Event('input'));refreshAccess();}`);
assert.equal(await evaluate(`JSON.parse(document.querySelector('#template-text').value).led.gpio`),10);
await evaluate(`document.querySelector('#template-apply').click()`);
await until(`accessSnapshot.board.led?.gpio===10`);
assert.deepEqual(await evaluate(`accessSnapshot.available_gpio`),[3]);
await evaluate(`{const t=JSON.parse(document.querySelector('#template-text').value);t.led=null;document.querySelector('#template-text').value=JSON.stringify(t);document.querySelector('#template-text').dispatchEvent(new Event('input'));document.querySelector('#template-apply').click();}`);
await until(`accessSnapshot.board.led===null`);
assert.deepEqual(await evaluate(`accessSnapshot.available_gpio`),[3,10]);
// Only the template owns wiring; action duration and explicit manual execution are separate.
assert.equal(await evaluate(`JSON.parse(document.querySelector('#template-text').value).outputs[0].name`),'Gate relay');
assert.equal(await evaluate(`'pulse_ms' in JSON.parse(document.querySelector('#template-text').value).outputs[0]`),false);
const beforeManual=(await(await fetch(base+'/test/state')).json()).posts.length;
assert.equal((await(await fetch(base+'/test/state')).json()).posts.filter(p=>p.path==='/api/actions/test').length,0);
await evaluate(`showTab('actions');openAction(accessSnapshot.actions.find(a=>a.id===1));document.querySelector('#action-form').elements.pulse_ms.value='9000';document.querySelector('#action-form').dispatchEvent(new Event('input'))`);
assert.equal(await evaluate(`document.querySelector('#action-test').disabled`),true);
assert.match(await evaluate(`document.querySelector('#action-test-hint').textContent`),/Unsaved/);
await evaluate(`openAction(accessSnapshot.actions.find(a=>a.id===1));document.querySelector('#action-test').click()`);
await until(`document.querySelector('#action-test-result').textContent.includes('manual test')`);
let manualPosts=(await(await fetch(base+'/test/state')).json()).posts.slice(beforeManual);
assert.equal(manualPosts.length,1);assert.equal(manualPosts[0].path,'/api/actions/test');
assert.deepEqual(manualPosts[0].data,{id:1,revision:await evaluate(`actionRevision`),confirm:true});
await evaluate(`openAction(accessSnapshot.actions.find(a=>a.id===2));document.querySelector('#action-test').click()`);
await until(`document.querySelector('#action-test-result').textContent.includes('MQTT queued (delivery unconfirmed)')`);
await evaluate(`showTab('hardware')`);
await until(`document.querySelector('#output-status-list').textContent.includes('GPIO 3')`);
await new Promise(r=>setTimeout(r,500));
const beforeSse=(await(await fetch(base+'/test/state')).json()).get_counts['/api/access'];
await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({output_on:true,pulse_until:0})});
await until(`document.querySelector('#output-status-list').textContent.includes('Logical ON · commanded LOW')`);
assert.equal((await(await fetch(base+'/test/state')).json()).get_counts['/api/access'],beforeSse);
await evaluate(`renderOutputStatus({...outputStatusSnapshot,boot_id:'rebooted-fixture',uptime_ms:10,outputs:outputStatusSnapshot.outputs.map(o=>({...o,logical_on:false,commanded_high:true,pulse_active:false,pulse_remaining_ms:0}))})`);
assert.match(await evaluate(`document.querySelector('#output-status-list').textContent`),/Logical OFF · commanded HIGH/);
await evaluate(`renderOutputStatus({...outputStatusSnapshot,uptime_ms:5,outputs:outputStatusSnapshot.outputs.map(o=>({...o,logical_on:true,commanded_high:false}))})`);
assert.match(await evaluate(`document.querySelector('#output-status-list').textContent`),/Logical OFF · commanded HIGH/);
await evaluate(`renderHistory(document.querySelector('#persistent-history'),[{source:'manual_test',name:'Manual action test',actions:'Gate [Toggle]',decision:1,action_ids_known:true,action_ids:[1],action_outcomes:[1],uptime_ms:10000}])`);
assert.match(await evaluate(`document.querySelector('#persistent-history').textContent`),/Manual action test/);
assert.doesNotMatch(await evaluate(`document.querySelector('#persistent-history').textContent`),/ID undefined|Authorized/);
// File review makes no writes and never supplies an omitted secret implicitly.
const beforeReview=(await(await fetch(base+'/test/state')).json()).posts.length;
await evaluate(`(async()=>{globalThis.restoreFixture=await api('/api/settings/export');reviewedSettings=validateSettingsFile(restoreFixture);renderSettingsReview();})()`);
assert.equal((await(await fetch(base+'/test/state')).json()).posts.length,beforeReview);
assert.equal(await evaluate(`document.querySelectorAll('[data-restore-scope]').length`),5);
for(const version of [1,2])assert.equal(await evaluate(`(()=>{const value=structuredClone(restoreFixture);delete value.sections.access;value.access_encoding='skac-compact-v${version}-base64';value.sections.access_compact=btoa('SKAP'+String.fromCharCode(${version},2,0,0,0,0));return validateSettingsFile(value)===value;})()`),true);
assert.equal(await evaluate(`(()=>{try{validateSettingsFile({...restoreFixture,target:'esp32'});return false;}catch{return true;}})()`),true);
assert.equal(await evaluate(`(()=>{try{validateSettingsFile({...restoreFixture,sections:{...restoreFixture.sections,auth:{...restoreFixture.sections.auth,password:'forbidden'}}});return false;}catch{return true;}})()`),true);
await evaluate(`prepareSettingsScope('mqtt')`);
assert.equal(await evaluate(`document.querySelector('#mqtt-form').elements.host.value`),'restored.example');
assert.equal(await evaluate(`document.querySelector('#mqtt-form').elements.password.required`),true);
await evaluate(`document.querySelector('#mqtt-form').requestSubmit()`);
assert.equal((await(await fetch(base+'/test/state')).json()).posts.length,beforeReview);
await evaluate(`document.querySelector('#mqtt-form').elements.password.value='public-fixture';document.querySelector('#mqtt-form').requestSubmit()`);
await until(`!restoreDrafts.has('mqtt')`);
const mqttPost=(await(await fetch(base+'/test/state')).json()).posts.findLast(p=>p.path==='/api/mqtt/config');assert.equal(mqttPost.data.enabled,false);assert.equal(mqttPost.data.host,'restored.example');assert.equal(mqttPost.data.password,'public-fixture');
await evaluate(`prepareSettingsScope('auth')`);
assert.equal(await evaluate(`admin.elements.password.required&&admin.elements.password_confirmation.required`),true);
await evaluate(`admin.elements.password.value='one';admin.elements.password_confirmation.value='two';admin.requestSubmit()`);
await until(`document.querySelector('#auth-message').textContent.includes('Passwords do not match')`);
assert.equal((await(await fetch(base+'/test/state')).json()).posts.some(p=>p.path==='/api/auth/config'),false);
// Disabled imported accounts still require a new password for a changed name.
await evaluate(`restoreDrafts.delete('auth');reviewedSettings.sections.auth.enabled=false;prepareSettingsScope('auth')`);
assert.equal(await evaluate(`!admin.elements.password.disabled&&admin.elements.password.required&&admin.elements.password_confirmation.required`),true);
await evaluate(`admin.elements.password.value='public-admin-draft';admin.elements.password_confirmation.value='public-admin-draft';prepareSettingsScope('ap')`);
await evaluate(`apForm.elements.password.value='public-ap-draft';apForm.elements.password_confirmation.value='public-ap-draft';document.querySelector('#wifi-clear').click()`);
await until(`!settingsDirty.has('wifi')`);await evaluate(`loadSettings()`);
assert.equal(await evaluate(`apForm.elements.ssid.value`),'Restored AP');assert.equal(await evaluate(`apForm.elements.password.value`),'public-ap-draft');
assert.equal(await evaluate(`admin.elements.username.value`),'restored-admin');assert.equal(await evaluate(`admin.elements.password.value`),'public-admin-draft');
// A late MQTT GET must preserve the newly reviewed identity and typed password.
await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({mqtt_external_host:'external-current.example',delay_mqtt:.2})});
await evaluate(`globalThis.delayedMqtt=loadMqtt();prepareSettingsScope('mqtt')`);
await evaluate(`document.querySelector('#mqtt-form').elements.password.value='public-mqtt-draft';delayedMqtt`);
assert.equal(await evaluate(`document.querySelector('#mqtt-form').elements.host.value`),'restored.example');assert.equal(await evaluate(`document.querySelector('#mqtt-form').elements.password.value`),'public-mqtt-draft');
// Scan selection is dirty even before typing and cannot be refreshed away.
await evaluate(`selectSsid('Public scanned choice');wifiForm.elements.password.value='public-scan-draft';loadSettings()`);
assert.equal(await evaluate(`wifiForm.elements.ssid.value`),'Public scanned choice');assert.equal(await evaluate(`wifiForm.elements.password.value`),'public-scan-draft');
// Ordinary disable ignores mismatched fields that have been hidden/disabled.
const authBefore=(await(await fetch(base+'/test/state')).json()).posts.filter(p=>p.path==='/api/auth/config').length;
await evaluate(`restoreDrafts.delete('auth');admin.elements.password.value='one';admin.elements.password_confirmation.value='two';admin.elements.enabled.checked=false;authFields();admin.requestSubmit()`);
await until(`document.querySelector('#auth-message').textContent.includes('Authentication disabled')`);
const authPosts=(await(await fetch(base+'/test/state')).json()).posts.filter(p=>p.path==='/api/auth/config');assert.equal(authPosts.length,authBefore+1);assert.deepEqual(authPosts.at(-1).data,{enabled:false});
assert.equal(await evaluate(`apForm.elements.ssid.value`),'Restored AP');assert.equal(await evaluate(`apForm.elements.password.value`),'public-ap-draft');
await evaluate(`document.querySelector('#mqtt-form').requestSubmit()`);await until(`!restoreDrafts.has('mqtt')`);
await evaluate(`apForm.requestSubmit()`);await until(`!restoreDrafts.has('ap')`);
await evaluate(`prepareSettingsScope('wifi')`);
assert.equal(await evaluate(`wifiForm.elements.password.required`),true);
assert.equal(await evaluate(`wifiForm.elements.ssid.value`),'Restored network');
await evaluate(`wifiForm.elements.password.value='public-network-fixture';wifiForm.requestSubmit()`);
await until(`!restoreDrafts.has('wifi')`);
for(const width of [320,390,1280]){await call('Emulation.setDeviceMetricsOverride',{width,height:844,deviceScaleFactor:1,mobile:width<600});for(const tab of ['hardware','actions','history']){await evaluate(`showTab('${tab}')`);assert.equal(await evaluate(`document.documentElement.scrollWidth<=innerWidth`),true);}}
await evaluate(`showTab('mqtt');refreshVisible()`);await until(`document.querySelector('#mqtt-delivery').textContent.includes('3 queued')`);assert.match(await evaluate(`document.querySelector('#mqtt-delivery').textContent`),/1 submitted \(unconfirmed\).*1 dropped/);
assert.deepEqual(exceptions,[]);console.log('PASS streamed profile, stable credential rows, unsaved form, history paging/outcomes, board draft, disabled action save, mobile layouts, template-owned physical outputs/roles, saved-action tests, live commanded SSE state and reviewed restore/password handling');
await call('Browser.close');ws.close();

} finally {
 chrome?.kill();server.kill();
 await new Promise(resolve=>setTimeout(resolve,200));
 await fs.rm(profile,{recursive:true,force:true});
}
