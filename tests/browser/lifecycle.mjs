// SPDX-License-Identifier: GPL-3.0-only
// Runs the actual embedded HTML against public synthetic APIs in isolated Chrome.
import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {spawn,spawnSync} from 'node:child_process';
import {once} from 'node:events';
import os from 'node:os';
import path from 'node:path';
import {createInterface} from 'node:readline';
import {fileURLToPath} from 'node:url';
import {startChrome} from './chrome.mjs';
const directory=path.dirname(fileURLToPath(import.meta.url));
const profile=await fs.mkdtemp(path.join(os.tmpdir(),'skac-browser-'));
const server=spawn('python3',[path.join(directory,'fixture.py')],{stdio:['ignore','pipe','inherit']});
const stopped=new Promise(resolve=>server.once('close',resolve));
const ready=createInterface({input:server.stdout});
let chrome,page;
try {
 const [port]=await Promise.race([
  once(ready,'line',{signal:AbortSignal.timeout(10000)}),
  once(server,'exit').then(([code,signal])=>{throw Error('API fixture exited before listening: '+(signal||code));})
 ]).catch(error=>{throw Error('Synthetic API fixture did not start: '+error.message,{cause:error});});
 ready.close();
 assert.match(port,/^[1-9]\d{0,4}$/,'Expected the fixture to report its loopback port');
 const base=`http://127.0.0.1:${port}`;
 chrome=startChrome(profile);
 page=await chrome.page();
 const {call,evaluate,navigate,reload,exceptions}=page;
 const nextPaint=()=>evaluate(`new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve())))`);

async function until(expression){for(let i=0;i<150;i++){if(await evaluate(expression))return;await new Promise(r=>setTimeout(r,30));}throw Error('Timed out: '+expression);}


const posts=async()=>(await(await fetch(base+'/test/state')).json()).posts;
await call('Emulation.setTimezoneOverride',{timezoneId:'Europe/Rome'});
await navigate(base+'/#hardware');
await until(`typeof accessSnapshot!=='undefined'&&accessSnapshot?.credentials?.length===2`);await evaluate(`window.confirm=()=>true`);
// Legacy routes land in System; the main navigation has the five product domains.
assert.equal(await evaluate(`location.hash+' '+document.documentElement.dataset.activeTab`),'#system/hardware system');
assert.deepEqual(await evaluate(`[...document.querySelectorAll('nav button')].map(b=>b.dataset.tab)`),['ble','profiles','actions','outputs','history','system']);
assert.equal(await evaluate(`['#tab-wifi','#tab-hardware','#tab-mqtt','#output-status-list','#action-test'].every(id=>document.querySelector(id)===null)`),true);
assert.equal(await evaluate(`['hardware','wifi','ap','mqtt','auth','backup','firmware','diagnostics'].every(id=>document.querySelector('#tab-system #sys-'+id))`),true);
// System sections are exclusive panels with deep links, browser history and a remembered section.
const visiblePanels=`[...document.querySelectorAll('.sys-panel')].filter(p=>p.offsetParent).map(p=>p.dataset.section).join()`;
assert.equal(await evaluate(visiblePanels),'hardware');
await evaluate(`document.querySelector('.subnav a[data-section=mqtt]').click()`);
assert.equal(await evaluate(`location.hash+' '+${visiblePanels}+' '+document.querySelector('.subnav a[aria-current=page]').dataset.section`),'#system/mqtt mqtt mqtt');
await evaluate(`history.back()`);await until(`location.hash==='#system/hardware'&&${visiblePanels}==='hardware'`);
await evaluate(`showTab('outputs');showTab('system')`);assert.equal(await evaluate(`location.hash+' '+${visiblePanels}`),'#system/hardware hardware');
await evaluate(`showTab('system/backup');showTab('history');showTab('system')`);assert.equal(await evaluate(`location.hash+' '+${visiblePanels}`),'#system/backup backup');
await evaluate(`showTab('system/ap')`);assert.equal(await evaluate(`location.hash+' '+${visiblePanels}`),'#system/wifi wifi');
await evaluate(`showTab('system/hardware')`);
await until(`document.querySelector('#template-text').value.includes('Public board A')`);
assert.equal(await evaluate(`'outputs' in JSON.parse(document.querySelector('#template-text').value)`),false);
await evaluate(`showTab('keypad/C0%3A00%3A00%3A00%3A00%3A01')`);
await until(`document.querySelectorAll('#credential-rows [data-credential]').length===1`);
assert.equal(await evaluate(`document.querySelector('#device-title').textContent`),'Outside');
// Suspend/Resume: one reversible keypad flag, visible on the page; credentials are untouched.
const credentialsBeforeSuspend=await evaluate(`JSON.stringify(accessSnapshot.credentials)`);
await evaluate(`window.confirm=()=>true;$('#keypad-suspend').click()`);
await until(`$('#keypad-suspend').textContent==='Resume keypad'&&$('#device-summary').textContent.includes('Suspended')`);
assert.deepEqual(await evaluate(`(async()=>(await fetch('/test/state').then(r=>r.json())).posts.filter(p=>p.data.op==='suspend_keypad').map(p=>[p.data.keypad,p.data.generation,p.data.suspended]))()`),[['C0:00:00:00:00:01',1,true]]);
assert.equal(await evaluate(`JSON.stringify(accessSnapshot.credentials)`),credentialsBeforeSuspend);
// The keypad list is already redrawn when the suspension is saved, before the user goes back to it.
await until(`$('#keypad-remove-status').textContent==='Keypad suspended.'`);
assert.ok(await evaluate(`[...$('#registered-keypads').querySelectorAll('.badge')].some(b=>b.textContent==='Suspended')`),'keypad list not redrawn on suspend');
await evaluate(`$('#keypad-back').click()`);
await evaluate(`showTab('keypad/C0%3A00%3A00%3A00%3A00%3A01')`);await until(`$('#keypad-suspend').textContent==='Resume keypad'`);
await evaluate(`$('#keypad-suspend').click()`);
await until(`$('#keypad-suspend').textContent==='Suspend keypad'&&!$('#device-summary').textContent.includes('Suspended')`);
await until(`$('#keypad-remove-status').textContent==='Keypad resumed.'`);
assert.ok(!await evaluate(`[...$('#registered-keypads').querySelectorAll('.badge')].some(b=>b.textContent==='Suspended')`),'keypad list not redrawn on resume');
await evaluate(`showTab('keypad/C0%3A00%3A00%3A00%3A00%3A01')`);await until(`document.querySelectorAll('#credential-rows [data-credential]').length===1`);
// A failed first access load must be retried by the live poll even when the access status signature is unchanged.
await evaluate(`(async()=>{
 while(liveBusy||accessRefreshPromise)await new Promise(requestAnimationFrame);
 await refreshVisible();
 accessSnapshot=null;accessLoaded=false;
 const rows=document.querySelector('#credential-rows');
 rows.replaceChildren();delete rows.dataset.signature;renderKeypadPage();
 window.__loadingText=document.querySelector('#credential-empty').textContent;
 await refreshVisible();
})()`);
assert.equal(await evaluate(`window.__loadingText`),'Loading credentials…');
assert.equal(await evaluate(`!!accessSnapshot&&document.querySelectorAll('#credential-rows [data-credential]').length===1&&!document.querySelector('#credential-table').hidden`),true);
await evaluate(`globalThis.firstRow=document.querySelector('#credential-rows [data-credential]');firstRow.querySelector('button').click();document.querySelector('#credential-form').elements.name.value='Unsaved name';document.querySelector('#credential-form').dispatchEvent(new Event('input'));`);
await evaluate(`refreshAccess()`);
assert.equal(await evaluate(`document.querySelector('#credential-rows [data-credential]')===firstRow`),true);
assert.equal(await evaluate(`document.querySelector('#credential-form').elements.name.value`),'Unsaved name');
// New observations are unconfigured until Save, even with a checked draft.
await evaluate(`document.querySelector('#credential-cancel').click()`);
const detected={keypad:'C0:00:00:00:00:01',generation:1,method:'Fingerprint',reference:12,last_event:2,last_seen_ms:9999};
await evaluate(`api('/test/control',{observations:[${JSON.stringify(detected)}]}).then(refreshAccess)`);
// Resource plan S1a: a keypad event (new sequence, same revision) refreshes observations
// through /api/access/live without re-reading the configuration.
{
 const state=async()=>(await fetch(base+'/test/state')).json();
 await evaluate(`(async()=>{while(liveBusy||accessRefreshPromise)await new Promise(requestAnimationFrame);await refreshVisible();})()`);
 const before=await state();
 const second={...detected,reference:13,last_event:3,last_seen_ms:9999};
 await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({sequence:before.event+1,observations:[detected,second]})});
 await evaluate(`refreshVisible()`);
 await until(`!!document.querySelector('[data-credential="C0:00:00:00:00:01|1|Fingerprint|13"]')`);
 const after=await state();
 assert.equal(after.access_reads,before.access_reads);
 assert.equal(after.live_reads,(before.live_reads||0)+1);
 await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({observations:[detected]})});
 await evaluate(`refreshAccess()`);
 // ADR-040: a full read refused with 503 while an HTTPS action runs is retried, not shown as an error.
 const reads=(await state()).access_reads;
 await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({busy_reads:2})});
 await evaluate(`refreshAccess()`);
 assert.equal((await state()).access_reads,reads+1);
 assert.equal((await state()).busy_reads,0);
}
const credentialPosts=async()=>(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='credential');
const initialCredentialWrites=(await credentialPosts()).length;
const detectedRow=`document.querySelector('[data-credential="C0:00:00:00:00:01|1|Fingerprint|12"]')`;
assert.match(await evaluate(`${detectedRow}.textContent`),/Unconfigured/);
await evaluate(`${detectedRow}.querySelector('button').click()`);
assert.deepEqual(await evaluate(`(()=>{
 const f=document.querySelector('#credential-form').elements;
 return [f.name.value,f.enabled.checked,f.enabled.closest('label').textContent.trim(),
  f.name.nextElementSibling.contains(f.enabled),f.profile.value];
})()`),['Fingerprint 12',true,'Enabled',true,'0']);
await evaluate(`{const f=document.querySelector('#credential-form');f.elements.profile.value='1';f.dispatchEvent(new Event('input'))};refreshAccess()`);
assert.equal((await credentialPosts()).length,initialCredentialWrites);
assert.match(await evaluate(`${detectedRow}.textContent`),/Unconfigured/);
await evaluate(`document.querySelector('#credential-cancel').click()`);
assert.equal((await credentialPosts()).length,initialCredentialWrites);
await evaluate(`${detectedRow}.querySelector('button').click();{const f=document.querySelector('#credential-form');f.elements.profile.value='1';f.dispatchEvent(new Event('input'))};document.querySelector('#credential-form').requestSubmit()`);
await until(`document.querySelector('#credential-save').textContent==='Saved on the controller.'`);
let writes=await credentialPosts();
assert.equal(writes.length,initialCredentialWrites+1);
assert.deepEqual([writes.at(-1).data.enabled,writes.at(-1).data.profile],[true,1]);
assert.match(await evaluate(`${detectedRow}.textContent`),/Configured/);
await evaluate(`${detectedRow}.querySelector('button').click()`);
assert.equal(await evaluate(`document.querySelector('#credential-form').elements.enabled.checked`),true);
await evaluate(`document.querySelector('#credential-form').elements.enabled.click();document.querySelector('#credential-form').requestSubmit()`);
await until(`document.querySelector('#credential-save').textContent==='Saved on the controller.'`);
assert.equal((await credentialPosts()).at(-1).data.enabled,false);
assert.match(await evaluate(`${detectedRow}.textContent`),/Disabled/);
await evaluate(`${detectedRow}.querySelector('button').click()`);
assert.equal(await evaluate(`document.querySelector('#credential-form').elements.enabled.checked`),false);
for(const [method,reference,expected,observed] of [['PIN',11,'PIN 11',true],['NFC',1,'NFC 1',true],['Lock',0,'Lock button',false]]){
 assert.deepEqual(await evaluate(`(()=>{openCredential({keypad:'C0:00:00:00:00:01',generation:1,method:${JSON.stringify(method)},reference:${reference},name:'',enabled:false,actions:[],observationOnly:${observed}});const f=document.querySelector('#credential-form').elements;return [f.name.value,f.name.placeholder,f.enabled.checked,f.profile.value]})()`),[expected,'',observed,'0']);
}
await evaluate(`credentialDirty=false;showTab('history');refreshHistory()`);
await until(`document.querySelectorAll('#persistent-history tbody tr').length===8`);
assert.match(await evaluate(`document.querySelector('#persistent-history').textContent`),/queued/i);
await evaluate(`document.querySelector('#tab-history [data-history-next]').click()`);
await until(`document.querySelectorAll('#persistent-history tbody tr').length===4&&document.querySelector('#persistent-history').textContent.includes('Sequence 12')`);
assert.equal(await evaluate(`document.querySelector('#persistent-history').textContent.includes('Sequence 8')`),false);
assert.equal(await evaluate(`document.querySelector('#tab-history [data-history-next]').disabled`),true);
assert.equal(await evaluate(`document.querySelector('#tab-history [data-history-prev]').disabled`),false);
await evaluate(`document.querySelector('#tab-history [data-history-prev]').click()`);
await until(`document.querySelectorAll('#persistent-history tbody tr').length===8&&document.querySelector('#persistent-history').textContent.includes('Sequence 8')`);
assert.equal(await evaluate(`document.querySelector('#persistent-history').textContent.includes('Sequence 9')`),false);
await evaluate(`showTab('system/hardware')`);
await until(`document.querySelector('#template-text').value.includes('Public board A')`);
await evaluate(`document.querySelector('#template-text').value+=' ';document.querySelector('#template-text').dispatchEvent(new Event('input'));refreshAccess()`);
assert.equal(await evaluate(`document.querySelector('#template-text').value.endsWith(' ')`),true);
// The board template owns board roles only; applying it does not touch outputs.
await evaluate(`{templateDirty=false;loadHardwareTemplate();const t=JSON.parse(document.querySelector('#template-text').value);t.led={gpio:10,active_low:true};t.button=null;document.querySelector('#template-text').value=JSON.stringify(t);document.querySelector('#template-text').dispatchEvent(new Event('input'));refreshAccess();}`);
assert.equal(await evaluate(`JSON.parse(document.querySelector('#template-text').value).led.gpio`),10);
await evaluate(`document.querySelector('#template-apply').click()`);
await until(`accessSnapshot.board.led?.gpio===10`);
assert.deepEqual(await evaluate(`accessSnapshot.available_gpio`),[3,4]);
assert.deepEqual(await evaluate(`accessSnapshot.outputs.map(o=>o.name)`),['Gate relay']);
await evaluate(`{const t=JSON.parse(document.querySelector('#template-text').value);t.led=null;document.querySelector('#template-text').value=JSON.stringify(t);document.querySelector('#template-text').dispatchEvent(new Event('input'));document.querySelector('#template-apply').click();}`);
await until(`accessSnapshot.board.led===null`);
assert.deepEqual(await evaluate(`accessSnapshot.available_gpio`),[3,4,10]);
let before=(await posts()).length;
await evaluate(`{const t=JSON.parse(document.querySelector('#template-text').value);t.outputs=[{name:'Relay',gpio:4,active_low:false,enabled:true}];document.querySelector('#template-text').value=JSON.stringify(t);document.querySelector('#template-apply').click();}`);
await until(`document.querySelector('#template-message').textContent.includes('do not contain outputs')`);
assert.equal((await posts()).length,before);
await evaluate(`templateDirty=false;loadHardwareTemplate()`);
// Outputs: graphical create, edit, disable and delete with template-aware GPIO choices.
await evaluate(`showTab('outputs')`);
await until(`document.querySelectorAll('#output-rows tr').length===1&&document.querySelector('#output-rows [data-live-state]').textContent==='OFF'`);
assert.match(await evaluate(`document.querySelector('#output-rows').textContent`),/Gate relay.*Used by Open gate.*3.*Active low.*OFF.*HIGH/);
await evaluate(`document.querySelector('#output-new').click()`);
assert.deepEqual(await evaluate(`[...document.querySelector('#output-gpio').options].map(o=>[o.value,o.disabled])`),[['',false],['3',true],['4',false],['10',false]]);
assert.match(await evaluate(`document.querySelector('#output-gpio').options[1].textContent`),/used by Gate relay/);
await evaluate(`{const f=document.querySelector('#output-form').elements;f.name.value='Buzzer';f.gpio.value='4';f.active_low.value='false';document.querySelector('#output-form').requestSubmit();}`);
await until(`accessSnapshot.outputs.length===2&&document.querySelector('#output-editor').hidden`);
let post=(await posts()).findLast(p=>p.path==='/api/access');
assert.deepEqual(post.data,{op:'output',revision:post.data.revision,name:'Buzzer',gpio:4,active_low:false,enabled:true});
await evaluate(`openOutput(accessSnapshot.outputs[1]);document.querySelector('#output-form').elements.enabled.checked=false;document.querySelector('#output-form').requestSubmit()`);
await until(`accessSnapshot.outputs[1].enabled===false&&document.querySelector('#output-rows tr:nth-child(2) [data-live-state]').textContent==='Disabled'`);
assert.equal((await posts()).findLast(p=>p.path==='/api/access').data.original,'Buzzer');
before=(await posts()).length;
await evaluate(`[...document.querySelectorAll('#output-rows tr')][0].querySelectorAll('button')[1].click()`);
await until(`document.querySelector('#output-message').textContent.includes('used by Open gate')`);
assert.equal((await posts()).length,before);
await evaluate(`[...document.querySelectorAll('#output-rows tr')][1].querySelectorAll('button')[1].click()`);
await until(`accessSnapshot.outputs.length===1&&document.querySelectorAll('#output-rows tr').length===1`);
assert.deepEqual((await posts()).findLast(p=>p.path==='/api/access').data,{op:'delete_output',revision:post.data.revision+2,name:'Buzzer'});
// The same eligibility calculation drives the GPIO list and Add output.
assert.equal(await evaluate(`(()=>{const available=accessSnapshot.available_gpio;
 accessSnapshot.available_gpio=[3];renderOutputs();
 const blocked=document.querySelector('#output-new').disabled;
 accessSnapshot.available_gpio=available;renderOutputs();
 return blocked&&!document.querySelector('#output-new').disabled;})()`),true);
// Actions: compact table, row-level Test with inline confirmation and feedback.
// New actions suggest a name from type and output until the user edits it.
assert.deepEqual(await evaluate(`(()=>{showTab('actions');openAction(null);const f=document.querySelector('#action-form').elements,out=f.output.value,names=[f.name.value];f.kind.value='http';f.kind.dispatchEvent(new Event('change'));names.push(f.name.value);f.kind.value='on';f.kind.dispatchEvent(new Event('change'));names.push(f.name.value);f.name.value='Custom';f.name.dispatchEvent(new Event('input',{bubbles:true}));f.kind.value='toggle';f.kind.dispatchEvent(new Event('change'));names.push(f.name.value);closeAction();return names.map(n=>n.replace(out,'<out>'))})()`),['Pulse <out>','HTTP Request','<out> ON','Custom']);
assert.deepEqual(await evaluate(`(()=>{openAction(null);const f=document.querySelector('#action-form').elements;f.kind.value='http';f.kind.dispatchEvent(new Event('change'));const state={visible:!document.querySelector('#action-http-fields').hidden,otherFieldsHidden:document.querySelector('#action-output-fields').hidden&&document.querySelector('#action-mqtt-fields').hidden,method:f.method.value,timeout:f.timeout_ms.value,hasUrlLimit:f.url.hasAttribute('maxlength'),bodyLimit:f.body.maxLength,bodyPlaceholder:f.body.placeholder};f.url.value='http://127.0.0.1:8080/action';f.headers.value='Authorization: Bearer synthetic';f.body.value='{\"event\":\"\${event_id}\"}';const bytes=new TextEncoder().encode(f.url.value+f.headers.value+f.body.value).length;closeAction();return {...state,bytes}})()`),{visible:true,otherFieldsHidden:true,method:'GET',timeout:'3000',hasUrlLimit:true,bodyLimit:2048,bodyPlaceholder:'',bytes:82});
assert.deepEqual(await evaluate(`(()=>{openAction(null);const f=document.querySelector('#action-form').elements;f.kind.value='http';f.kind.dispatchEvent(new Event('change'));f.url.value='https://é.example';f.body.value='€';f.url.dispatchEvent(new Event('input',{bubbles:true}));f.body.dispatchEvent(new Event('input',{bubbles:true}));const counts=['action-url-bytes','action-body-bytes','action-http-budget'].map(id=>document.getElementById(id).textContent);closeAction();return counts})()`),['18 / 1024 bytes','3 / 2048 bytes','21 / 3072 total bytes']);
assert.deepEqual(await evaluate(`(()=>{openAction(null);const f=document.querySelector('#action-form').elements;f.kind.value='http';f.kind.dispatchEvent(new Event('change'));const visible=!document.querySelector('#action-http-fields').hidden&&document.querySelector('#action-output-fields').hidden&&document.querySelector('#action-mqtt-fields').hidden;const defaults=[f.method.value,f.timeout_ms.value,f.http_escape_mode.value,f.mqtt_escape_mode.value,!f.expand];closeAction();return [visible,...defaults]})()`),[true,'GET','3000','text','text',true]);
// Contextual template help appears below MQTT Payload, HTTP custom headers and HTTP Body with consistent wording and only the 5 supported variables.
assert.deepEqual(await evaluate(`(()=>{const ids=['mqtt-template-help','http-headers-template-help','http-body-template-help'];const texts=ids.map(id=>document.getElementById(id).textContent);const allFive=texts.every(t=>['\${event_id}','\${credential}','\${keypad}','\${method}','\${timestamp}','\\\\\${...}'].every(v=>t.includes(v)));const noLegacy=texts.every(t=>!['\${boot_id}','\${sequence}','\${action_id}','$$'].some(v=>t.includes(v)));const headerScope=texts[1].includes('Header values')&&texts[1].includes('Authorization');return [allFive,noLegacy,headerScope,!document.querySelector('[name="expand"]')];})()`),[true,true,true,true]);
await evaluate(`showTab('actions');openAction(null);document.querySelector('#action-form').elements.name.value='Disabled test action';document.querySelector('#action-form').elements.enabled.checked=false;document.querySelector('#action-form').requestSubmit()`);
await until(`accessSnapshot.actions.some(action=>action.name==='Disabled test action')&&document.querySelectorAll('#action-rows tr:not(.feedback-row)').length===3`);
assert.equal((await posts()).findLast(p=>p.path==='/api/access'&&p.data.op==='action').data.enabled,false);
assert.equal(await evaluate(`document.querySelector('[data-action-test="3"]').disabled`),true);
assert.match(await evaluate(`document.querySelector('#action-rows tr').textContent`),/Open gate.*Pulse.*Gate relay.*1000 ms/);
// No request is sent for disabled, missing or stale output targets, even after the first Test click.
before=(await posts()).length;
assert.deepEqual(await evaluate(`(()=>{const state=outputStatusSnapshot,target=accessSnapshot.outputs[0],button=document.querySelector('[data-action-test="1"]');
 button.click();target.enabled=false;paintOutputStates();button.click();
 const disabled=button.disabled&&button.textContent==='Test';target.enabled=true;
 renderOutputStatus({...state,outputs:[]});const missing=button.disabled;
 renderOutputStatus(state);invalidateOutputReport();const stale=button.disabled&&document.querySelector('#action-rows [data-live-state]').textContent==='Unknown';
 renderOutputStatus(state);return [disabled,missing,stale,!button.disabled];})()`),[true,true,true,true]);
assert.equal((await posts()).length,before);
before=(await posts()).length;
await evaluate(`document.querySelector('[data-action-test="1"]').click()`);
assert.equal(await evaluate(`document.querySelector('[data-action-test="1"]').textContent`),'Run now');
assert.equal((await posts()).length,before);
await evaluate(`document.querySelector('[data-action-test="1"]').click()`);
await until(`document.querySelector('[data-action-feedback="1"]').textContent.includes('manual test')`);
let manualPosts=(await posts()).slice(before);
assert.equal(manualPosts.length,1);assert.equal(manualPosts[0].path,'/api/actions/test');
assert.deepEqual(manualPosts[0].data,{id:1,revision:await evaluate(`accessSnapshot.revision`),confirm:true});
await until(`document.querySelector('#action-rows [data-live-state]').classList.contains('pulse')`);
await evaluate(`document.querySelector('[data-action-test="2"]').click();document.querySelector('[data-action-test="2"]').click()`);
await until(`document.querySelector('[data-action-feedback="2"]').textContent.includes('MQTT queued (delivery unconfirmed)')`);
await evaluate(`[...document.querySelectorAll('#action-rows tr:not(.feedback-row)')][0].querySelectorAll('button')[2].click()`);
await until(`document.querySelector('[data-action-feedback="1"]').textContent.includes('Used by Open. Remove it from those profiles first.')`);
await evaluate(`[...document.querySelectorAll('#action-rows tr:not(.feedback-row)')][2].querySelectorAll('button')[2].click()`);
await until(`accessSnapshot.actions.length===2`);
// HTTP action lifecycle uses the normal editor and saved-action Test flow. Secret request fields are redacted on reads and stay out of rows and errors.
await evaluate(`openAction(null);const f=document.querySelector('#action-form').elements;f.kind.value='http';f.kind.dispatchEvent(new Event('change'));f.name.value='Synthetic webhook';f.url.value='http://127.0.0.1:8080/action';f.method.value='POST';f.headers.value='Authorization: Bearer synthetic';f.body.value=String.fromCharCode(9,34,233).repeat(511)+'\\r\\n';f.timeout_ms.value='1500';document.querySelector('#action-form').requestSubmit()`);
await until(`accessSnapshot.actions.some(action=>action.kind==='http')`);
await evaluate(`window.httpAction=()=>accessSnapshot.actions.find(action=>action.kind==='http')`);
assert.equal(await evaluate(`httpAction().secrets_configured`),true);
assert.equal(await evaluate(`JSON.stringify(httpAction()).includes('Bearer synthetic')`),false);
let httpPost=(await posts()).findLast(post=>post.path==='/api/access'&&post.data.op==='action');
assert.deepEqual([httpPost.data.kind,httpPost.data.url,httpPost.data.method,httpPost.data.headers,httpPost.data.body.length,new TextEncoder().encode(httpPost.data.body).length,httpPost.data.timeout_ms],
 ['http','http://127.0.0.1:8080/action','POST','Authorization: Bearer synthetic',1534,2045,1500]);
assert.doesNotMatch(await evaluate(`document.querySelector('#action-rows').textContent`),/Bearer synthetic|127\.0\.0\.1/);
assert.equal(await evaluate(`actionLabel(httpAction())`),'HTTP Request · POST');
assert.equal(await evaluate(`(()=>{openAction(httpAction());const f=document.querySelector('#action-form').elements;const ok=f.output.selectedIndex===0&&f.output.value===accessSnapshot.outputs[0].name;closeAction();return ok})()`),true);
await evaluate(`document.querySelector('[data-action-test="'+httpAction().id+'"]').click()`);
assert.equal(await evaluate(`document.querySelector('[data-action-feedback="'+httpAction().id+'"]').textContent`),'Send POST request “Synthetic webhook”?');
await evaluate(`document.querySelector('[data-action-test="'+httpAction().id+'"]').click()`);
await until(`document.querySelector('[data-action-feedback="'+httpAction().id+'"]').textContent.includes('HTTP request queued')`);
await until(`document.querySelector('#http-delivery').textContent.includes('HTTP 204')`);
assert.match(await evaluate(`document.querySelector('#http-delivery').textContent`),/Synthetic webhook: HTTP response received · HTTP 204 · device action not confirmed · event \d+/);
await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({http_status:{queued:1,submitted:1,responses:1,failed:1,dropped:0,last_action_id:3,last_event_sequence:9,last_status:503,last_outcome:'failed'}})});
await evaluate(`refreshVisible()`);
await until(`document.querySelector('#http-delivery').textContent.includes('HTTP 503')`);
assert.doesNotMatch(await evaluate(`document.querySelector('#action-rows').textContent+' '+document.querySelector('#http-delivery').textContent+' '+document.querySelector('[data-action-feedback="'+httpAction().id+'"]').textContent`),/Bearer synthetic|127\.0\.0\.1/);
await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({http_action_body:String.fromCharCode(9,34,233).repeat(511)+'\r\n',http_status:{queued:1,submitted:1,responses:1,failed:0,dropped:0,last_action_id:3,last_event_sequence:8,last_status:204,last_outcome:'response'}})});
await evaluate(`refreshVisible()`);
await evaluate(`(async()=>{await openAction(httpAction())})()`);
assert.deepEqual(await evaluate(`(()=>{const f=document.querySelector('#action-form').elements;return [f.url.value,f.method.value,f.auth_mode.value,f.bearer_token.value,document.querySelector('#action-bearer-configured').hidden,f.headers.value,f.body.value]})()`),['http://127.0.0.1:8080/action','POST','bearer','',false,'',String.fromCharCode(9,34,233).repeat(511)+'\n']);
await evaluate(`const formFields=document.querySelector('#action-form').elements;formFields.name.value='Renamed webhook';document.querySelector('#action-form').requestSubmit()`);
await until(`httpAction().name==='Renamed webhook'`);
httpPost=(await posts()).findLast(post=>post.path==='/api/access'&&post.data.op==='action');
assert.equal(httpPost.data.url,'http://127.0.0.1:8080/action');assert.equal('bearer_token' in httpPost.data,false);assert.equal(httpPost.data.auth_mode,'bearer');assert.equal(httpPost.data.body,String.fromCharCode(9,34,233).repeat(511)+'\r\n');
assert.equal(await evaluate(`httpAction().secrets_configured`),true);
await evaluate(`(async()=>{await openAction(httpAction());const replacementFields=document.querySelector('#action-form').elements;replacementFields.url.value='http://127.0.0.1:8080/replacement';replacementFields.method.value='PUT';replacementFields.headers.value='Content-Type: text/plain';replacementFields.body.value='test';document.querySelector('#action-form').requestSubmit()})()`);
await until(`httpAction().method==='PUT'`);
httpPost=(await posts()).findLast(post=>post.path==='/api/access'&&post.data.op==='action');
assert.equal(httpPost.data.url,'http://127.0.0.1:8080/replacement');
// Dedicated Bearer editing recognizes the legacy header, rejects custom Authorization conflicts,
// never returns the token, preserves it on unrelated edits, and removes it by selecting None.
await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;f.headers.value='Authorization: Basic conflict';document.querySelector('#action-form').requestSubmit();await new Promise(r=>setTimeout(r,0));})()`);
assert.match(await evaluate(`document.querySelector('#action-save').textContent`),/Remove the custom Authorization header/);
const beforeBearerPosts=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').length;
await evaluate(`(async()=>{const f=document.querySelector('#action-form').elements;f.headers.value='Content-Type: text/plain';f.bearer_token.value='replacement-secret';document.querySelector('#action-form').requestSubmit()})()`);
await until(`document.querySelector('#action-editor').hidden&&accessSnapshot.revision!==actionRevision`);
assert.deepEqual(await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;return [f.auth_mode.value,document.querySelector('#action-bearer-configured').hidden,f.bearer_token.value]})()`),['bearer',false,'']);
httpPost=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').at(-1);
assert.equal(httpPost.data.bearer_token,'replacement-secret');
assert.deepEqual(await evaluate(`(async()=>{const r=await fetch('/api/actions/details',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({id:httpAction().id,revision:accessSnapshot.revision})});const d=await r.json();return [d.token_configured,'token' in d,JSON.stringify(d).includes('replacement-secret')]})()`),[true,false,false]);
// The dedicated token is never present in the details response, even though its configured flag is true.
await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;f.name.value='Token preserved';document.querySelector('#action-form').requestSubmit()})()`);
await until(`httpAction().name==='Token preserved'`);
httpPost=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').at(-1);
assert.equal('bearer_token' in httpPost.data,false);assert.equal(httpPost.data.auth_mode,'bearer');
// Canceling an unsaved replacement leaves the stored token and request untouched.
let actionWriteCount=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').length;
await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;f.bearer_token.value='cancelled-secret';document.querySelector('#action-cancel').click()})()`);
assert.equal((await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').length,actionWriteCount);
assert.deepEqual(await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;return [f.bearer_token.value,document.querySelector('#action-bearer-configured').hidden]})()`),['',false]);
actionWriteCount=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').length;
await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;f.auth_mode.value='none';f.auth_mode.dispatchEvent(new Event('change'));document.querySelector('#action-form').requestSubmit()})()`);
await until(`document.querySelector('#action-editor').hidden&&accessSnapshot.revision!==actionRevision`);
assert.deepEqual(await evaluate(`(async()=>{await openAction(httpAction());const f=document.querySelector('#action-form').elements;return [f.auth_mode.value,document.querySelector('#action-bearer-configured').hidden,f.bearer_token.value]})()`),['none',true,'']);
httpPost=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').at(-1);
assert.equal(httpPost.data.auth_mode,'none');assert.equal('bearer_token' in httpPost.data,false);
assert(beforeBearerPosts<(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').length);
await evaluate(`(async()=>{await openAction(httpAction());const disabledFields=document.querySelector('#action-form').elements;disabledFields.enabled.checked=false;document.querySelector('#action-form').requestSubmit()})()`);
await until(`httpAction().enabled===false`);
assert.equal(await evaluate(`document.querySelector('[data-action-test="'+httpAction().id+'"]').disabled`),true);
await evaluate(`(async()=>{await openAction(httpAction());const enabledFields=document.querySelector('#action-form').elements;enabledFields.enabled.checked=true;document.querySelector('#action-form').requestSubmit()})()`);
await until(`httpAction().enabled===true`);
await evaluate(`const id=httpAction().id;closeAction();window.confirm=()=>true;deleteAction(httpAction())`);
await until(`!accessSnapshot.actions.some(action=>action.kind==='http')`);
// A single custom non-Bearer Authorization header remains editable with Authentication set to None.
await evaluate(`(()=>{openAction(null);const f=document.querySelector('#action-form').elements;f.kind.value='http';f.kind.dispatchEvent(new Event('change'));f.name.value='Manual auth header';f.url.value='http://127.0.0.1:8080/manual';f.headers.value='Authorization: Basic custom';document.querySelector('#action-form').requestSubmit()})()`);
await until(`accessSnapshot.actions.some(a=>a.name==='Manual auth header')`);
assert.deepEqual(await evaluate(`(async()=>{await openAction(accessSnapshot.actions.find(a=>a.name==='Manual auth header'));const f=document.querySelector('#action-form').elements;return [f.auth_mode.value,f.headers.value,document.querySelector('#action-bearer-configured').hidden]})()`),['none','Authorization: Basic custom',true]);
await evaluate(`(async()=>{const a=accessSnapshot.actions.find(a=>a.name==='Manual auth header');closeAction();window.confirm=()=>true;await deleteAction(a)})()`);
await until(`!accessSnapshot.actions.some(a=>a.name==='Manual auth header')`);
// Creating a dedicated Bearer action sends the secret only in the save request, and preserves JSON escape_mode.
await evaluate(`(()=>{openAction(null);const f=document.querySelector('#action-form').elements;f.kind.value='http';f.kind.dispatchEvent(new Event('change'));f.name.value='Dedicated Bearer';f.url.value='http://127.0.0.1:8080/bearer';f.http_escape_mode.value='json';f.body.value='{"c":"\${credential}"}';f.auth_mode.value='bearer';f.auth_mode.dispatchEvent(new Event('change'));f.bearer_token.value='created-secret';document.querySelector('#action-form').requestSubmit()})()`);
await until(`accessSnapshot.actions.some(a=>a.name==='Dedicated Bearer')`);
httpPost=(await posts()).filter(p=>p.path==='/api/access'&&p.data.op==='action').at(-1);
assert.equal(httpPost.data.auth_mode,'bearer');assert.equal(httpPost.data.bearer_token,'created-secret');assert.equal(httpPost.data.escape_mode,'json');
assert.doesNotMatch(JSON.stringify(await evaluate(`accessSnapshot.actions.find(a=>a.name==='Dedicated Bearer')`)),/created-secret/);
assert.deepEqual(await evaluate(`(async()=>{await openAction(accessSnapshot.actions.find(a=>a.name==='Dedicated Bearer'));const f=document.querySelector('#action-form').elements;return [f.auth_mode.value,f.bearer_token.value,document.querySelector('#action-bearer-configured').hidden,f.http_escape_mode.value]})()`),['bearer','',false,'json']);
await evaluate(`(async()=>{const a=accessSnapshot.actions.find(a=>a.name==='Dedicated Bearer');closeAction();window.confirm=()=>true;await deleteAction(a)})()`);
await until(`!accessSnapshot.actions.some(a=>a.name==='Dedicated Bearer')`);
await evaluate(`(async()=>{await openAction({id:9,kind:'http',name:'Restored webhook',enabled:false,timeout_ms:3000,secrets_configured:false})})()`);
assert.deepEqual(await evaluate(`(()=>{const f=document.querySelector('#action-form').elements;return [f.url.required,f.url.placeholder,f.headers.placeholder,document.querySelector('#action-http-private-note').textContent]})()`),[true,'Re-enter saved URL','Re-enter saved headers','Saved request details were redacted. Enter URL, headers and body again to enable this restored action.']);
await evaluate(`closeAction()`);
// MQTT substitution is automatic without an expand checkbox; Payload escaping switches between text and json.
await evaluate(`openAction(accessSnapshot.actions.find(action=>action.kind==='mqtt'));const mqttJsonFields=document.querySelector('#action-form').elements;mqttJsonFields.mqtt_escape_mode.value='json';document.querySelector('#action-form').requestSubmit()`);
await until(`accessSnapshot.actions.find(action=>action.kind==='mqtt').escape_mode==='json'`);
let mqttActionPost=(await posts()).findLast(post=>post.path==='/api/access'&&post.data.op==='action');
assert.equal(mqttActionPost.data.escape_mode,'json');assert.equal('expand' in mqttActionPost.data,false);
await evaluate(`openAction(accessSnapshot.actions.find(action=>action.kind==='mqtt'));const mqttTextFields=document.querySelector('#action-form').elements;mqttTextFields.mqtt_escape_mode.value='text';document.querySelector('#action-form').requestSubmit()`);
await until(`accessSnapshot.actions.find(action=>action.kind==='mqtt').escape_mode==='text'`);
mqttActionPost=(await posts()).findLast(post=>post.path==='/api/access'&&post.data.op==='action');
assert.equal(mqttActionPost.data.escape_mode,'text');assert.equal('expand' in mqttActionPost.data,false);
// MQTT payloads are multi-line text with the HTTP body's 2048-byte limit.
const multiline='Credenziale: ${credential}\nEsito: ${decision}\nMotivo: ${reason}';
assert.deepEqual(await evaluate(`(()=>{openAction(accessSnapshot.actions.find(action=>action.kind==='mqtt'));const f=document.querySelector('#action-form').elements;f.payload.value=${JSON.stringify(multiline)};f.payload.dispatchEvent(new Event('input',{bubbles:true}));const seen=[f.payload.tagName,f.payload.maxLength,f.payload.value===${JSON.stringify(multiline)},document.querySelector('#action-payload-bytes').textContent];document.querySelector('#action-form').requestSubmit();return seen})()`),['TEXTAREA',2048,true,multiline.length+' / 2048 bytes']);
await until(`accessSnapshot.actions.find(action=>action.kind==='mqtt').payload.includes('\\n')`);
assert.equal((await posts()).findLast(post=>post.path==='/api/access'&&post.data.op==='action').data.payload,multiline);
// Multi-byte text over the limit is refused before sending; an untouched CRLF payload is saved as stored.
assert.deepEqual(await evaluate(`(()=>{const action=accessSnapshot.actions.find(action=>action.kind==='mqtt'),f=document.querySelector('#action-form').elements;openAction(action);f.payload.value='è'.repeat(1025);document.querySelector('#action-form').requestSubmit();const refused=[document.querySelector('#action-save').textContent,document.querySelector('#action-payload-bytes').className];openAction({...action,payload:'a\\r\\nb'});const kept=payloadToSave();f.payload.value='a\\nc';const edited=payloadToSave();closeAction();return [...refused,kept,edited]})()`),['Payload exceeds the 2048-byte limit.','err','a\r\nb','a\nc']);
// Live commanded state reaches the Outputs table through SSE without polling the profile.
await evaluate(`showTab('outputs')`);
await until(`document.querySelector('#output-rows [data-live-state]').textContent==='OFF'`);
await until(`outputStreamFresh()&&!liveBusy`);
const beforeSse=(await(await fetch(base+'/test/state')).json()).get_counts['/api/access'];
await fetch(base+'/test/control',{method:'POST',body:JSON.stringify({output_on:true,pulse_until:0})});
await until(`document.querySelector('#output-rows [data-live-state]').textContent==='ON'&&document.querySelector('#output-rows [data-live-command]').textContent==='LOW'`);
assert.equal((await(await fetch(base+'/test/state')).json()).get_counts['/api/access'],beforeSse);
await evaluate(`renderOutputStatus({...outputStatusSnapshot,boot_id:'rebooted-fixture',uptime_ms:10,outputs:outputStatusSnapshot.outputs.map(o=>({...o,logical_on:false,commanded_high:true,pulse_active:false,pulse_remaining_ms:0}))})`);
assert.equal(await evaluate(`document.querySelector('#output-rows [data-live-state]').textContent+'/'+document.querySelector('#output-rows [data-live-command]').textContent`),'OFF/HIGH');
await evaluate(`renderOutputStatus({...outputStatusSnapshot,uptime_ms:5,outputs:outputStatusSnapshot.outputs.map(o=>({...o,logical_on:true,commanded_high:false}))})`);
assert.equal(await evaluate(`document.querySelector('#output-rows [data-live-state]').textContent+'/'+document.querySelector('#output-rows [data-live-command]').textContent`),'OFF/HIGH');
await evaluate(`renderOutputStatus({...outputStatusSnapshot,uptime_ms:20,fault:true,outputs:outputStatusSnapshot.outputs.map(o=>({...o,fault:true}))})`);
assert.equal(await evaluate(`document.querySelector('#output-rows [data-live-state]').textContent+'/'+document.querySelector('#output-health').hidden`),'Fault/false');
await evaluate(`renderOutputStatus({...outputStatusSnapshot,uptime_ms:30,fault:false,outputs:outputStatusSnapshot.outputs.map(o=>({...o,fault:false}))})`);
await evaluate(`renderHistory(document.querySelector('#persistent-history'),[{source:'manual_test',name:'Manual action test',actions:'Gate [Toggle]',decision:1,action_ids_known:true,action_ids:[1],action_outcomes:[1],uptime_ms:10000}])`);
assert.match(await evaluate(`document.querySelector('#persistent-history').textContent`),/Manual action test/);
assert.doesNotMatch(await evaluate(`document.querySelector('#persistent-history').textContent`),/ID undefined|Authorized/);
// File review makes no writes and never supplies an omitted secret implicitly.
const beforeReview=(await(await fetch(base+'/test/state')).json()).posts.length;
await evaluate(`(async()=>{globalThis.restoreFixture=await api('/api/settings/export');reviewedSettings=validateSettingsFile(restoreFixture);renderSettingsReview();})()`);
assert.equal((await(await fetch(base+'/test/state')).json()).posts.length,beforeReview);
assert.equal(await evaluate(`document.querySelectorAll('[data-restore-scope]').length`),6);
assert.equal(await evaluate(`(()=>{const value=structuredClone(restoreFixture);delete value.sections.access;value.access_encoding='skac-compact-v10-base64';value.sections.access_compact=btoa('SKAP'+String.fromCharCode(10,2,0,0,0,0));return validateSettingsFile(value)===value;})()`),true);
// Files from older firmware (compact v1-v9, JSON schema 7) are refused with a clear message.
for(const version of [1,2,3,4,5,6,7,8,9])assert.match(await evaluate(`(()=>{const value=structuredClone(restoreFixture);delete value.sections.access;value.access_encoding='skac-compact-v${version}-base64';value.sections.access_compact=btoa('SKAP'+String.fromCharCode(${version},2,0,0,0,0));try{validateSettingsFile(value);return '';}catch(error){return error.message;}})()`),/older firmware/);
assert.match(await evaluate(`(()=>{const value=structuredClone(restoreFixture);value.sections.access={...value.sections.access,schema:7};try{validateSettingsFile(value);return '';}catch(error){return error.message;}})()`),/older firmware/);
assert.equal(await evaluate(`(()=>{try{validateSettingsFile({...restoreFixture,target:'esp32'});return false;}catch{return true;}})()`),true);
// Unsupported SKAP versions, or a label that does not match the profile, are
// refused before any write.
for(const [label,version] of [[10,9],[10,11],[11,11]])assert.equal(await evaluate(`(()=>{const value=structuredClone(restoreFixture);delete value.sections.access;value.access_encoding='skac-compact-v${label}-base64';value.sections.access_compact=btoa('SKAP'+String.fromCharCode(${version},2,0,0,0,0));try{validateSettingsFile(value);return false;}catch{return true;}})()`),true);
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
assert.equal(await evaluate(`ntpForm.elements.ntp_server.value`),'pool.ntp.org');
await evaluate(`prepareSettingsScope('ntp');loadSettings()`);
assert.equal(await evaluate(`ntpForm.elements.ntp_server.value`),'192.168.1.53');
assert.equal(await evaluate(`api('/api/wifi/config').then(config=>config.ntp_server)`),'pool.ntp.org');
await evaluate(`ntpForm.requestSubmit()`);
await until(`!restoreDrafts.has('ntp')`);
assert.equal(await evaluate(`api('/api/wifi/config').then(config=>config.ntp_server)`),'192.168.1.53');
assert.equal(await evaluate(`validateSettingsFile({...restoreFixture,sections:{...restoreFixture.sections,network:{...restoreFixture.sections.network,wifi:{ssid:'Legacy network',password_set:false}}}}).sections.network.wifi.ntp_server===undefined`),true);
await evaluate(`prepareSettingsScope('wifi')`);
assert.equal(await evaluate(`wifiForm.elements.password.required`),true);
assert.equal(await evaluate(`wifiForm.elements.ssid.value`),'Restored network');
await evaluate(`wifiForm.elements.password.value='public-network-fixture';wifiForm.requestSubmit()`);
await until(`!restoreDrafts.has('wifi')`);
const shots=process.env.SKAC_SCREENSHOTS;if(shots)await fs.mkdir(shots,{recursive:true});
for(const width of [320,390,1280]){await call('Emulation.setDeviceMetricsOverride',{width,height:844,deviceScaleFactor:1,mobile:width<600});for(const tab of ['ble','outputs','actions','history','system']){await evaluate(`showTab('${tab}');scrollTo(0,0)`);await nextPaint();assert.equal(await evaluate(`document.documentElement.scrollWidth<=innerWidth`),true,tab+' overflows at '+width);if(shots&&width!==320){const image=await call('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,clip:{x:0,y:0,width,height:await evaluate(`document.documentElement.scrollHeight`),scale:1}});await fs.writeFile(path.join(shots,`${tab}-${width}.png`),Buffer.from(image.data,'base64'));}}}
if(shots){await call('Emulation.setDeviceMetricsOverride',{width:390,height:844,deviceScaleFactor:1,mobile:true});for(const [tab,open] of [['outputs','openOutput(accessSnapshot.outputs[0])'],['actions','openAction(accessSnapshot.actions[0])']]){await evaluate(`showTab('${tab}');${open};document.documentElement.dataset.theme='dark'`);await nextPaint();const image=await call('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,clip:{x:0,y:0,width:390,height:await evaluate(`document.documentElement.scrollHeight`),scale:1}});await fs.writeFile(path.join(shots,`${tab}-editor-dark-390.png`),Buffer.from(image.data,'base64'));await evaluate(`closeOutput();closeAction();applyTheme(theme)`);}}
await evaluate(`showTab('system/mqtt');refreshVisible()`);await until(`document.querySelector('#mqtt-delivery').textContent.includes('3 queued')`);assert.match(await evaluate(`document.querySelector('#mqtt-delivery').textContent`),/1 submitted \(unconfirmed\).*1 dropped/);
// A direct Wi-Fi page reload reads the saved hostname before starting a slow scan.
// Clock: an unset board shows UTC, what it really uses; the browser zone is the first
// suggestion in the list. The POSIX rule is derived in the browser and checked against
// the host time-zone database.
assert.deepEqual(await evaluate(`[ntpForm.elements.timezone_name.value,ntpForm.elements.timezone.value,$('#ntp-zone-hint').textContent]`),['UTC','UTC0','']);
const zoneList=JSON.parse(await evaluate(`JSON.stringify([...ntpForm.elements.timezone_name.options].map(o=>[o.value,o.textContent]))`));
assert.deepEqual(zoneList[0],['UTC','UTC']);assert.equal(zoneList[1][0],'Europe/Rome');assert.match(zoneList[1][1],/^Europe\/Rome \(UTC\+[12], this browser\)$/);
assert.deepEqual(zoneList.at(-1),['','Custom rule']);assert.ok(zoneList.some(([value,text])=>value==='Asia/Calcutta'&&text==='Asia/Calcutta (UTC+5:30)'));
await evaluate(`ntpForm.elements.timezone_name.value='Europe/Rome';ntpForm.elements.timezone_name.onchange()`);
assert.equal(await evaluate(`ntpForm.elements.timezone.value`),'<+01>-1<+02>,M3.5.0/2,M10.5.0/3');
assert.match(await evaluate(`document.querySelector('#clock-status').textContent`),/Board time: 2026-12-06 10:00 \+01 · synchronized 2 min ago/);
const zones=['Europe/Rome','Europe/London','America/New_York','America/St_Johns','Australia/Sydney','Australia/Lord_Howe','Asia/Kolkata','Asia/Kathmandu','America/Sao_Paulo','Pacific/Chatham','UTC'];
const rules=JSON.parse(await evaluate(`JSON.stringify(${JSON.stringify(zones)}.map(z=>[z,posixRule(z).rule]))`));
assert.deepEqual(rules.slice(0,3),[['Europe/Rome','<+01>-1<+02>,M3.5.0/2,M10.5.0/3'],['Europe/London','<+00>0<+01>,M3.5.0/1,M10.5.0/2'],['America/New_York','<-05>5<-04>,M3.2.0/2,M11.1.0/2']]);
const tzCheck=spawnSync('python3',['-c',`import json,os,sys,time
from datetime import datetime,timezone
from zoneinfo import ZoneInfo
year=datetime.now(timezone.utc).year
bad=[]
for zone,rule in json.load(sys.stdin):
    os.environ['TZ']=rule;time.tzset()
    for t in range(int(datetime(year,1,1,tzinfo=timezone.utc).timestamp()),int(datetime(year+1,1,1,tzinfo=timezone.utc).timestamp()),900):
        if time.localtime(t).tm_gmtoff!=datetime.fromtimestamp(t,ZoneInfo(zone)).utcoffset().total_seconds():bad.append((zone,rule,t));break
print(json.dumps(bad))`],{input:JSON.stringify(rules),encoding:'utf8'});
assert.equal(tzCheck.status,0,tzCheck.stderr);assert.deepEqual(JSON.parse(tzCheck.stdout),[]);
await evaluate(`const savedNtp=ntpForm.elements.ntp_server;savedNtp.value='time.fixture.test';savedNtp.dispatchEvent(new Event('input',{bubbles:true}));ntpForm.requestSubmit()`);
await until(`document.querySelector('#toast-ntp').textContent==='Clock settings saved.' && ntpForm.elements.ntp_server.value==='time.fixture.test' && !ntpForm.querySelector('button').disabled`);
let clock=await(await fetch(base+'/test/state')).json();
assert.deepEqual([clock.timezone,clock.timezone_name],['<+01>-1<+02>,M3.5.0/2,M10.5.0/3','Europe/Rome']);
// A custom rule is the advanced path; it saves without a zone name.
await evaluate(`{document.querySelector('#toast-ntp').textContent='';const field=ntpForm.elements.timezone;field.value='CET-1CEST,M3.5.0,M10.5.0/3';field.dispatchEvent(new Event('input',{bubbles:true}));ntpForm.requestSubmit()}`);
await until(`document.querySelector('#toast-ntp').textContent==='Clock settings saved.' && ntpForm.elements.timezone_name.value===''`);
clock=await(await fetch(base+'/test/state')).json();
assert.deepEqual([clock.timezone,clock.timezone_name],['CET-1CEST,M3.5.0,M10.5.0/3','']);
await evaluate(`history.replaceState(null,'','#system/wifi');api('/test/control',{wifi_requests:[],delay_wifi_scan:1.5})`);
const previousPage=await evaluate(`performance.timeOrigin`);
await reload();
await until(`performance.timeOrigin!==${previousPage} && document.querySelector('#ntp-server')?.value==='time.fixture.test'`);
assert.equal(await evaluate(`document.querySelector('#ntp-timezone').value`),'CET-1CEST,M3.5.0,M10.5.0/3');
assert.equal(await evaluate(`ntpForm.elements.timezone_name.value+'|'+document.querySelector('#ntp-advanced').open`),'|true');
await until(`document.querySelector('#wifi-scan')?.textContent==='Scanning…'`);
const wifiRequests=(await(await fetch(base+'/test/state')).json()).wifi_requests;
assert.deepEqual(wifiRequests.slice(0,2),['/api/wifi/config','/api/wifi/scan']);
// Compact wizard polls keep the registered snapshot and selected device intact.
await evaluate(`api('/test/control',{login_hold:true})`);
await evaluate(`$('#add-keypad').click();const login=$('#account-login');login.elements.email.value='public@example.invalid';login.elements.password.value='fixture';login.requestSubmit()`);
await until(`accountBusy&&!accountSubmitting`);
await evaluate(`refreshKeypad()`);
assert.equal(await evaluate(`$('#pair-status').textContent`),'Loading your devices');
assert.equal(await evaluate(`keypadSnapshot.keypads.length`),2);
await evaluate(`api('/test/control',{login_hold:false,login_at:1}).then(refreshKeypad)`);
await until(`wizardStep===2&&!!document.querySelector('[name=keypad-choice]')`);
// The firmware refuses association while the BLE search runs: the button waits for it instead of failing the first click.
await evaluate(`api('/test/control',{scanning:true}).then(refreshKeypad)`);
await evaluate(`document.querySelector('[name=keypad-choice]').click()`);
assert.deepEqual(await evaluate(`[$('#pair-button').disabled,$('#pair-button').textContent]`),[true,'Searching…']);
await evaluate(`api('/test/control',{scanning:false}).then(refreshKeypad)`);
await until(`!$('#pair-button').disabled&&$('#pair-button').textContent==='Associate this keypad'`);
await evaluate(`$('#pair-button').click()`);
await until(`pairStarted&&wizardStep===3`);
await evaluate(`refreshKeypad()`);
assert.equal(await evaluate(`$('#pair-status').textContent`),'Discovering keypad services');
assert.equal(await evaluate(`selectedDevice.id`),'C0:00:00:00:00:01');
await evaluate(`api('/test/control',{progress_error:true}).then(refreshKeypad)`);
assert.equal(await evaluate(`$('#pair-status').textContent`),'json error');
await evaluate(`api('/test/control',{progress_error:false,pair:false,pair_failed:true,pair_status:'Keypad link failed'}).then(refreshKeypad)`);
assert.equal(await evaluate(`$('#pair-status').textContent`),'Keypad link failed');
assert.equal(await evaluate(`$('#pair-retry').hidden`),false);
await evaluate(`$('#pair-retry').click();$('#pair-button').click()`);
await until(`pairStarted&&wizardStep===3`);
await evaluate(`api('/test/control',{pair:false,step:7,pair_event_seen:true}).then(refreshKeypad)`);
assert.equal(await evaluate(`wizardStep`),4);
assert.equal(await evaluate(`$('#wizard-done').hidden`),false);
await evaluate(`closeWizard()`);
assert.equal(await evaluate(`location.hash`),'#keypad/C0%3A00%3A00%3A00%3A00%3A01');
// Profiles (ADR-045): schedules and per-action conditions live in a profile;
// a credential picks one profile and keeps its own single use.
const accessPosts=async op=>(await posts()).filter(p=>p.path==='/api/access'&&p.data.op===op);
await evaluate(`api('/test/scenario',{name:'populated'}).then(()=>{showTab('profiles');return refreshAccess();})`);
await until(`!document.querySelector('#schedule-new').disabled&&document.querySelectorAll('#profile-rows tr').length===2`);
assert.match(await evaluate(`$('#schedule-list').textContent`),/No schedules/);
assert.match(await evaluate(`$('#profile-rows').textContent`),/Open.*Open gate.*Any time.*2 credentials/);
await evaluate(`{$('#schedule-new').click();const f=$('#schedule-form');f.elements.name.value='Working hours';f.requestSubmit()}`);
await until(`$('#schedule-message').textContent==='Schedule saved.'`);
assert.deepEqual((await accessPosts('schedule')).at(-1).data.windows,[{days:31,start:480,end:1080}]);
assert.deepEqual([(await accessPosts('schedule')).at(-1).data.slot,(await accessPosts('schedule')).at(-1).data.name],[1,'Working hours']);
await until(`$('#schedule-list').textContent.includes('Mon, Tue, Wed, Thu, Fri · 08:00–18:00')`);
await evaluate(`[...document.querySelectorAll('#profile-rows button')][0].click()`);
assert.deepEqual(await evaluate(`[[...$('#profile-form').elements.schedule.options].map(o=>o.textContent),document.querySelectorAll('#profile-actions select[name=condition]').length,$('#profile-related').textContent]`),
 [['Any time','Working hours'],2,'Used byOutsidePublic fingerInsideOther finger']);
await evaluate(`{const f=$('#profile-form');f.elements.schedule.value='1';
 const select=document.querySelector('#profile-actions input[value="1"]').closest('label').querySelector('select');select.value='always';f.requestSubmit()}`);
await until(`$('#profile-save').textContent==='Saved on the controller.'`);
assert.deepEqual((await accessPosts('profile')).at(-1).data,{op:'profile',revision:(await accessPosts('profile')).at(-1).data.revision,slot:1,name:'Open',actions:[1],conditions:['always'],schedule:1});
// An in-use profile cannot be deleted; a new unused one can.
await evaluate(`$('#profile-delete').click()`);
assert.match(await evaluate(`$('#profile-save').textContent`),/in use/);
await evaluate(`{$('#profile-new').click();const f=$('#profile-form');f.elements.name.value='Guest';document.querySelector('#profile-actions input[value="2"]').click();f.requestSubmit()}`);
await until(`$('#profile-save').textContent==='Saved on the controller.'&&$('#profile-title').textContent==='Guest'`);
assert.deepEqual([(await accessPosts('profile')).at(-1).data.slot,(await accessPosts('profile')).at(-1).data.actions],[0,[2]]);
await evaluate(`window.confirm=()=>true;$('#profile-delete').click()`);
await until(`$('#profile-message').textContent==='Profile deleted.'&&$('#profile-editor').hidden`);
assert.equal((await accessPosts('delete_profile')).at(-1).data.slot,3);
await evaluate(`location.hash='#keypad/C0%3A00%3A00%3A00%3A00%3A01'`);
const finger=`document.querySelector('[data-credential="C0:00:00:00:00:01|1|Fingerprint|4"]')`;
await until(`!!${finger}`);
await evaluate(`${finger}.querySelector('button').click()`);
assert.deepEqual(await evaluate(`[[...$('#credential-form').elements.profile.options].map(o=>o.textContent),$('#credential-form').elements.profile.value,$('#credential-profile-hint').textContent]`),
 [['No profile · runs no action','Default access of this keypad','Open','Notify'],'1','Runs Open gate · Working hours.']);
await evaluate(`{const f=$('#credential-form');f.elements.single_use.checked=true;f.requestSubmit()}`);
await until(`document.querySelector('#credential-save').textContent==='Saved on the controller.'`);
const phaseB=(await credentialPosts()).at(-1).data;
assert.deepEqual([phaseB.profile,phaseB.single_use,phaseB.consumed,'actions' in phaseB,'schedule' in phaseB],[1,true,0,false,false]);
assert.match(await evaluate(`${finger}.textContent`),/Single use/);
assert.match(await evaluate(`${finger}.textContent`),/Open gate · GPIO Pulse · 1000 ms · Always/);
assert.match(await evaluate(`${finger}.textContent`),/Schedule: Working hours/);
assert.deepEqual(await evaluate(`(()=>{openCredential({keypad:'C0:00:00:00:00:01',generation:1,method:'Lock',reference:0,name:'Front button',enabled:true,profile:2});return [$('#credential-danger').hidden,$('#credential-form').elements.profile.value];})()`),[true,'2']);
// Default access: off by default, all types when turned on, then unsaved
// credentials of a selected type start from the default profile.
await evaluate(`$('#credential-cancel').click()`);
assert.deepEqual(await evaluate(`[$('#default-access-form').elements.profile.value,$('#default-methods').disabled,$('#default-access-hint').textContent]`),['0',true,'Off: credentials without settings of their own run no action.']);
await evaluate(`{const f=$('#default-access-form');f.elements.profile.value='2';f.dispatchEvent(new Event('input'));f.requestSubmit()}`);
await until(`$('#default-access-save').textContent==='Default access is on.'`);
assert.deepEqual((await accessPosts('default_access')).at(-1).data,{op:'default_access',revision:(await accessPosts('default_access')).at(-1).data.revision,keypad:'C0:00:00:00:00:01',generation:1,profile:2,methods:['PIN','Fingerprint','NFC']});
assert.match(await evaluate(`$('#default-access-hint').textContent`),/SwitchBot app/);
assert.deepEqual(await evaluate(`(()=>{openCredential({keypad:'C0:00:00:00:00:01',generation:1,method:'PIN',reference:30,name:'',enabled:false,observationOnly:true});const v=$('#credential-form').elements.profile.value;$('#credential-cancel').click();
 openCredential({keypad:'C0:00:00:00:00:01',generation:1,method:'Lock',reference:0,name:'',enabled:false});return [v,$('#credential-form').elements.profile.value,[...$('#credential-form').elements.profile.options].some(o=>o.value==='default')];})()`),['default','0',false]);
await evaluate(`$('#credential-cancel').click()`);
// Learning a covered credential keeps it on the keypad's Default access.
await evaluate(`{openCredential({keypad:'C0:00:00:00:00:01',generation:1,method:'PIN',reference:30,name:'',enabled:false,observationOnly:true});const f=$('#credential-form');f.elements.name.value='Courier';f.requestSubmit()}`);
await until(`$('#credential-save').textContent==='Saved on the controller.'`);
assert.equal((await credentialPosts()).at(-1).data.profile,'default');
const courier=`document.querySelector('[data-credential="C0:00:00:00:00:01|1|PIN|30"]')`;
await until(`!!${courier}&&${courier}.textContent.includes('Notify · Default access')`);
assert.match(await evaluate(`$('#credential-profile-hint').textContent`),/Follows this keypad's Default access \(Notify\)/);
await evaluate(`$('#credential-cancel').click()`);
await evaluate(`showTab('profiles')`);
await until(`$('#profile-rows').textContent.includes('Default access of Outside')`);
await evaluate(`location.hash='#keypad/C0%3A00%3A00%3A00%3A00%3A01'`);
await until(`!!${finger}`);
await evaluate(`$('#credential-cancel').click();${finger}.querySelector('button').click()`);
// The credential is consumed while its editor is open: saving the stale form is refused.
await evaluate(`api('/test/control',{consume:true})`);
const consumedWrites=(await credentialPosts()).length;
await evaluate(`$('#credential-form').requestSubmit()`);
await until(`document.querySelector('#credential-save').textContent==='Not saved: the configuration changed. Refresh and try again.'&&document.querySelector('#credential-save').dataset.state==='error'`);
assert.equal((await credentialPosts()).length,consumedWrites+1);
await evaluate(`refreshAccessLive()`);
await until(`${finger}.textContent.includes('Disabled · single use')`);
assert.equal(await evaluate(`accessSnapshot.consumed`),1);
await evaluate(`$('#credential-save').textContent='Saving…'`);
await until(`!('state' in $('#credential-save').dataset)`);
await evaluate(`$('#credential-cancel').click()`);
assert.deepEqual(exceptions,[]);console.log('PASS five-domain navigation, legacy routes, board template without outputs, output create/edit/disable/delete with GPIO choices, action table with row Test/Edit/Delete, live commanded SSE state, history paging, stable credential rows, explicit credential authorization on Save, mobile layouts and reviewed restore/password handling, clock card with browser-derived time zones verified against the host database, custom POSIX rule saved and reloaded, profiles with schedules and conditions, in-use profile protection, credential profile selection, per-keypad Default access, single use and stale editors after consumption');
} catch(error) {
 if(page?.exceptions.length)console.error('Uncaught browser errors:',page.exceptions);
 const stderr=chrome?.stderr();
 if(stderr)console.error('Chrome stderr:\n'+stderr);
 throw error;
} finally {
 ready.close();
 server.kill();
 await Promise.all([stopped,chrome?.close()]);
 await fs.rm(profile,{recursive:true,force:true});
}
