// SPDX-License-Identifier: GPL-3.0-only
// Reproducible visual evidence for the real embedded page against fixture.py.
import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

const directory=path.dirname(fileURLToPath(import.meta.url));
const output=path.resolve(process.env.SKAC_UI_REVIEW_DIR||path.join(directory,'../../build/ui-review'));
const profile=await fs.mkdtemp(path.join(os.tmpdir(),'skac-visual-'));
const chromeBinary=process.env.CHROME_BIN||(process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'google-chrome');
const fixture=spawn('python3',[path.join(directory,'fixture.py')],{stdio:['ignore','pipe','inherit']});
let chrome,ws;
const failures=[],exceptions=[],records=[];
const routes=[['keypads','ble'],['associate','associate'],['keypad','keypad/C0%3A00%3A00%3A00%3A00%3A01'],['profiles','profiles'],['outputs','outputs'],['actions','actions'],['history','history'],['hardware','system/hardware'],['wifi','system/wifi'],['ap','system/wifi'],['mqtt','system/mqtt'],['auth','system/auth'],['backup','system/backup'],['firmware','system/firmware'],['diagnostics','system/diagnostics']];
const systemCrops={hardware:'#sys-hardware',wifi:'#network',ap:'#sys-ap',mqtt:'#sys-mqtt',auth:'#sys-auth',backup:'#sys-backup',firmware:'#sys-firmware',diagnostics:'#sys-diagnostics'};
const widths=[1440,1024,390,320],themes=['light','dark'];
try{
 const port=await new Promise((resolve,reject)=>{let data='';fixture.stdout.on('data',chunk=>{data+=chunk;if(data.includes('\n'))resolve(Number(data.trim()));});fixture.on('error',reject);fixture.on('exit',code=>reject(Error('Fixture exited: '+code)));});
 const base=`http://127.0.0.1:${port}`;
 chrome=spawn(chromeBinary,['--headless=new','--remote-debugging-port=0','--user-data-dir='+profile,'--no-first-run','--no-default-browser-check','about:blank'],{stdio:'ignore'});
 let chromeError;chrome.on('error',error=>{chromeError=error;});let debugPort;
 for(let i=0;i<150;i++){if(chromeError)throw chromeError;try{debugPort=(await fs.readFile(path.join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];break;}catch{await new Promise(resolve=>setTimeout(resolve,100));}}
 if(!debugPort)throw Error('Chrome debugging endpoint unavailable; set CHROME_BIN.');
 const target=await(await fetch(`http://127.0.0.1:${debugPort}/json/new?${base}/`,{method:'PUT'})).json();
 ws=new WebSocket(target.webSocketDebuggerUrl);await new Promise((resolve,reject)=>{ws.onopen=resolve;ws.onerror=reject;});
 let next=0;const pending=new Map();
 ws.onmessage=event=>{const data=JSON.parse(event.data);if(data.method==='Runtime.exceptionThrown')exceptions.push(data.params.exceptionDetails.text);if(data.id&&pending.has(data.id)){const [resolve,reject]=pending.get(data.id);pending.delete(data.id);data.error?reject(Error(JSON.stringify(data.error))):resolve(data.result);}};
 function call(method,params={}){return new Promise((resolve,reject)=>{const id=++next,timer=setTimeout(()=>{pending.delete(id);reject(Error('CDP timeout '+method));},15000);pending.set(id,[value=>{clearTimeout(timer);resolve(value);},error=>{clearTimeout(timer);reject(error);}]);ws.send(JSON.stringify({id,method,params}));});}
 async function evaluate(expression){const result=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));return result.result.value;}
 async function until(expression){for(let i=0;i<200;i++){if(await evaluate(expression))return;await new Promise(resolve=>setTimeout(resolve,50));}throw Error('Timed out: '+expression);}
 async function reset(name='populated'){
  const response=await fetch(base+'/test/scenario',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({name})});assert.equal(response.status,200);
  globalThis.visualNavigation=(globalThis.visualNavigation||0)+1;
  await call('Page.navigate',{url:base+'/?visual-reset='+globalThis.visualNavigation+'#ble'});
  await until(`document.readyState==='complete'&&location.search.includes('visual-reset=')&&typeof showTab==='function'&&typeof accessSnapshot!=='undefined'&&typeof keypadSnapshot!=='undefined'`);
  await evaluate(`refreshAccess();refreshKeypad();refreshHistory()`);
  await new Promise(resolve=>setTimeout(resolve,180));
 }
 async function capture(name,width,theme,tag='populated',extra={}){
  await call('Emulation.setDeviceMetricsOverride',{width,height:1050,deviceScaleFactor:1,mobile:width<600});
  await evaluate(`theme=${JSON.stringify(theme)};applyTheme(${JSON.stringify(theme)});showTab(${JSON.stringify(extra.route||'ble')});scrollTo(0,0)`);
  if(extra.action)await evaluate(extra.action);
  let keyboardFocus=null;
  if(extra.key){
   await evaluate('document.activeElement?.blur()');
   await call('Input.dispatchKeyEvent',{type:'keyDown',key:'Tab',code:'Tab',modifiers:extra.key==='shift-tab'?8:0});
   await call('Input.dispatchKeyEvent',{type:'keyUp',key:'Tab',code:'Tab',modifiers:extra.key==='shift-tab'?8:0});
   keyboardFocus=await evaluate(`({target:document.activeElement?.id||document.activeElement?.getAttribute('aria-label')||document.activeElement?.textContent?.trim().slice(0,60),visible:document.activeElement?.matches(':focus-visible')&&parseFloat(getComputedStyle(document.activeElement).outlineWidth)>=3,rect:(()=>{const r=document.activeElement?.getBoundingClientRect();return r?{x:r.x,y:r.y,width:r.width,height:r.height}:null})()})`);
   assert.equal(keyboardFocus.visible,true,`${name} keyboard focus-visible (${extra.key})`);
   assert.ok(keyboardFocus.rect?.width>0&&keyboardFocus.rect?.height>0,`${name} keyboard target has a visible box`);
  }
  if(extra.wait)await until(extra.wait);
  await new Promise(resolve=>setTimeout(resolve,140));
  const dims=await evaluate(`({width:innerWidth,scrollWidth:document.documentElement.scrollWidth,height:Math.min(16384,Math.max(innerHeight,document.documentElement.scrollHeight))})`);
  assert.equal(dims.width,width,`${name} viewport width`);
  let clip={x:0,y:0,width,height:dims.height,scale:1};
  if(extra.cropSelector)clip=await evaluate(`(()=>{const r=document.querySelector(${JSON.stringify(extra.cropSelector)})?.getBoundingClientRect();if(!r)throw Error('Missing screenshot crop');return{x:Math.max(0,r.left),y:Math.max(0,r.top+scrollY),width:Math.min(innerWidth-r.left,r.width),height:Math.max(240,r.height),scale:1}})()`);
  const screenshot=await call('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,fromSurface:true,clip});
  const file=`${name}__${tag}__${theme}__${width}.png`;
  await fs.writeFile(path.join(output,file),Buffer.from(screenshot.data,'base64'));
  records.push({file,route:name,scenario:tag,theme,width,documentHeight:dims.height,horizontalOverflow:dims.scrollWidth>dims.width,keyboardFocus});
 }
 await call('Runtime.enable');await call('Page.enable');await fs.mkdir(output,{recursive:true});
 await reset('populated');
 // All embedded navigation routes and System subsections in the requested viewport/theme matrix.
 for(const [label,route] of routes){
  for(const width of widths)for(const theme of themes){
   await evaluate(`showTab(${JSON.stringify(route)});scrollTo(0,0)`);
   await new Promise(resolve=>setTimeout(resolve,100));
   const state=await evaluate(`({tab:document.documentElement.dataset.activeTab,route:location.hash})`);
   assert.equal(state.tab,label==='keypad'?'keypad':label==='associate'?'associate':(['hardware','wifi','ap','mqtt','auth','backup','firmware','diagnostics'].includes(label)?'system':label==='keypads'?'ble':label),'route '+label);
   const wait=label==='keypad'?`document.querySelectorAll('#device-history tbody tr').length>0`:label==='history'?`document.querySelectorAll('#persistent-history tbody tr').length>0`:undefined;
   await capture(label,width,theme,'populated',{route,cropSelector:systemCrops[label],wait});
  }
 }
 // Empty state, deliberately long installation labels, fixture errors, and live update evidence.
 for(const scenario of ['empty','long-names','error','live']){
  await reset(scenario);
  if(scenario==='live'){
   await until(`accessLoaded===true&&accessSnapshot?.credentials?.length===3`);
   await fetch(base+'/test/control',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({event:7,output_on:true})});
   await evaluate(`refreshAccess()`);
  }
  const selections=scenario==='empty'?[['keypads','ble'],['outputs','outputs'],['actions','actions'],['history','history'],['associate','associate']]:scenario==='error'?[['keypads','ble'],['keypad','keypad/C0%3A00%3A00%3A00%3A00%3A01'],['outputs','outputs'],['actions','actions'],['history','history'],['mqtt','system/mqtt']]:scenario==='live'?[['keypad','keypad/C0%3A00%3A00%3A00%3A00%3A01'],['outputs','outputs'],['actions','actions'],['history','history']]:[['keypads','ble'],['keypad','keypad/C0%3A00%3A00%3A00%3A00%3A01'],['outputs','outputs'],['actions','actions']];
  for(const [label,route] of selections){
   await evaluate(`showTab(${JSON.stringify(route)});scrollTo(0,0);refreshAccess();refreshKeypad();refreshHistory()`);
   await new Promise(resolve=>setTimeout(resolve,240));
   if(scenario==='empty'&&label==='keypads'){assert.match(await evaluate(`document.querySelector('#keypad-state').textContent`),/No associated keypads/);assert.equal(await evaluate(`!document.querySelector('#keypad-state').hidden`),true);}
   if(scenario==='empty'&&label==='outputs'){assert.match(await evaluate(`document.querySelector('#output-empty').textContent`),/No outputs yet/);assert.equal(await evaluate(`!document.querySelector('#output-empty').hidden`),true);}
   if(scenario==='empty'&&label==='actions'){assert.match(await evaluate(`document.querySelector('#action-empty').textContent`),/Add an action/);assert.equal(await evaluate(`!document.querySelector('#action-empty').hidden`),true);}
   if(scenario==='long-names'&&label==='outputs'){assert.match(await evaluate(`document.querySelector('#output-rows').textContent`),/Main north entrance electromagnetic lock output/);assert.equal(await evaluate(`getComputedStyle(document.querySelector('#output-rows')).display!=='none'`),true);}
   if(scenario==='error'&&label==='outputs')await until(`document.querySelector('#output-message').textContent.includes('Synthetic fixture error')`);
   if(scenario==='error'&&label==='keypads')await until(`document.querySelector('#keypad-state').textContent.includes('Synthetic fixture error')`);
   if(scenario==='live'&&label==='outputs')await until(`document.querySelector('[data-live-state]')?.textContent==='ON'`);
   if(scenario==='live'&&label==='keypad')await until(`document.querySelector('.detected-badge')?.textContent==='Just detected'`);
   const historyTarget=label==='keypad'?'device-history':label==='history'?'persistent-history':null;
   // The error fixture fails /api/history, so the visible failure message is the expected state.
   const wait=!historyTarget?undefined:scenario==='error'?`document.querySelector('#${historyTarget==='device-history'?'device-history-message':'history-message'}').textContent.includes('Synthetic fixture error')`:`document.querySelectorAll('#${historyTarget} tbody tr').length>0`;
   for(const width of [1440,390])for(const theme of themes)await capture(label,width,theme,scenario,{route,cropSelector:scenario==='error'&&label==='mqtt'?systemCrops.mqtt:undefined,wait});
  }
 }
 // Editors are opened through the page's real UI functions; focus is a separate keyboard-state capture.
 await reset('populated');
 const editors=[
  ['output-editor','outputs','openOutput(accessSnapshot.outputs[0])'],
  ['action-editor','actions','openAction(accessSnapshot.actions[0])'],
  ['profile-editor','profiles','openProfile(accessSnapshot.profiles[0])'],
  ['credential-editor','keypad/C0%3A00%3A00%3A00%3A00%3A01',"openCredential(accessSnapshot.credentials.find(c=>c.keypad==='C0:00:00:00:00:01'))"],
 ];
 for(const [label,route,action] of editors){
  await evaluate(`showTab(${JSON.stringify(route)});refreshAccess()`);await until(`accessSnapshot?.credentials?.length===3`);
  for(const width of [1440,390])for(const theme of themes)await capture(route.split('/')[0]+'-'+label,width,theme,'editor',{route,action});
 }
 await reset('populated');
 assert.equal(await evaluate(`accessSnapshot.credentials.filter(c=>c.keypad==='C0:00:00:00:00:01').length`),2,'Lock and fingerprint mappings on one keypad');
 assert.equal(await evaluate(`accessSnapshot.credentials.some(c=>c.method==='Lock')`),true,'Lock mapping fixture');
 for(const [label,route] of [['outputs','outputs'],['actions','actions'],['wifi','system/wifi'],['associate','associate']]){
  await evaluate(`showTab(${JSON.stringify(route)});scrollTo(0,0)`);
  for(const theme of themes)await capture(label,390,theme,'keyboard-focus',{route,key:'tab'});
  await evaluate(`showTab(${JSON.stringify(route)});scrollTo(0,0)`);
  for(const theme of themes)await capture(label,390,theme,'keyboard-shift-focus',{route,key:'shift-tab'});
 }
 // BBB-derived Wi-Fi handoff route: fixture supplies actual embedded handoff HTML and three deterministic states.
 for(const [stateName,needle] of [['handoff-connecting','Connecting to your Wi-Fi'],['handoff-ready','Wi-Fi connected'],['handoff-failure','Could not connect']]){
  await fetch(base+'/test/scenario',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({name:stateName})});
  for(const width of widths)for(const theme of themes){
   await call('Emulation.setDeviceMetricsOverride',{width,height:1050,deviceScaleFactor:1,mobile:width<600});
   await evaluate(`localStorage.setItem('skac-ui-theme',${JSON.stringify(theme)})`);
   await call('Page.navigate',{url:base+'/wifi-handoff?visual-state='+stateName+'&theme='+theme+'&width='+width});
   await until(`document.readyState==='complete'&&document.querySelector('main')`);
   assert.equal(await evaluate(`document.documentElement.dataset.theme`),theme,`handoff ${stateName} ${theme} theme`);
   await until(`document.body.textContent.includes(${JSON.stringify(needle)})`);
   if(stateName==='handoff-ready')await until(`getComputedStyle(document.querySelector('#ready-box')).display!=='none'`);
   if(stateName==='handoff-failure')await until(`getComputedStyle(document.querySelector('#error-box')).display!=='none'`);
   const dim=await evaluate(`({width:innerWidth,height:Math.max(innerHeight,document.documentElement.scrollHeight)})`);
   const image=await call('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,clip:{x:0,y:0,width:dim.width,height:dim.height,scale:1}});
   const file=`wifi-handoff__${stateName}__${theme}__${width}.png`;await fs.writeFile(path.join(output,file),Buffer.from(image.data,'base64'));
   records.push({file,route:'wifi-handoff',scenario:stateName,theme,width,documentHeight:dim.height,horizontalOverflow:false});
  }
 }
 // Captures stay synthetic and local; verify no sideways overflow in the smallest viewports.
 const overflows=records.filter(record=>record.width<=390&&record.horizontalOverflow);
 await fs.writeFile(path.join(output,'report.json'),JSON.stringify({createdAt:new Date().toISOString(),fixture:'tests/browser/fixture.py (loopback synthetic API)',chromeBinary,routes,widths,themes,screenshotCount:records.length,smallViewportOverflow:overflows,exceptions,files:records},null,2)+'\n');
 assert.deepEqual(overflows,[],`Horizontal overflow at small viewports: ${overflows.map(item=>item.file).join(', ')}`);
 assert.deepEqual(exceptions,[],'Browser runtime exceptions');
 await call('Browser.close');
}finally{
 ws?.close();chrome?.kill();fixture.kill();await new Promise(resolve=>setTimeout(resolve,200));await fs.rm(profile,{recursive:true,force:true});
}

// Contact sheets provide a compact index while preserving each PNG for full-size review.
const sheetScript=`from PIL import Image,ImageDraw,ImageFont\nfrom pathlib import Path\nimport json\np=Path(${JSON.stringify(output)})\nrows=json.loads((p/'report.json').read_text())['files']\nthumb_w,thumb_h=300,260\nfor theme in ('light','dark'):\n for width in (1440,1024,390,320):\n  selected=[r for r in rows if r['theme']==theme and r['width']==width and r['scenario']=='populated']\n  if not selected: continue\n  cols=3; cell_h=thumb_h+34; sheet=Image.new('RGB',(cols*thumb_w,((len(selected)+cols-1)//cols)*cell_h),'#e5e7eb'); d=ImageDraw.Draw(sheet)\n  for i,r in enumerate(selected):\n   img=Image.open(p/r['file']).convert('RGB'); img.thumbnail((thumb_w-12,thumb_h))\n   x=(i%cols)*thumb_w+6;y=(i//cols)*cell_h+25\n   sheet.paste(img,(x,y));d.text((x,y-18),r['route'],fill='#111827')\n  sheet.save(p/f'contact-{theme}-{width}.jpg',quality=86)\n# Scenario sheets at the two review widths.\nfor scenario in ('empty','long-names','error','live','editor','keyboard-focus'):\n for theme in ('light','dark'):\n  selected=[r for r in rows if r['theme']==theme and r['width'] in (1440,390) and r['scenario']==scenario]\n  if not selected: continue\n  cols=3;cell_h=thumb_h+34;sheet=Image.new('RGB',(cols*thumb_w,((len(selected)+cols-1)//cols)*cell_h),'#e5e7eb');d=ImageDraw.Draw(sheet)\n  for i,r in enumerate(selected):\n   img=Image.open(p/r['file']).convert('RGB');img.thumbnail((thumb_w-12,thumb_h));x=(i%cols)*thumb_w+6;y=(i//cols)*cell_h+25\n   sheet.paste(img,(x,y));d.text((x,y-18),r['route']+' '+str(r['width']),fill='#111827')\n  sheet.save(p/f'contact-{scenario}-{theme}.jpg',quality=86)\n`;
const sheet=spawn('python3',['-c',sheetScript],{stdio:'inherit'});
const code=await new Promise(resolve=>sheet.on('exit',resolve));
if(code!==0)throw Error('Contact sheet generation failed.');
console.log(`PASS ${records.length} visual captures, ${routes.length} routes, widths ${widths.join('/')}, light/dark; evidence: ${output}`);
