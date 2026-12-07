// SPDX-License-Identifier: GPL-3.0-only
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {EventEmitter, on} from 'node:events';

const chromeBinary=process.env.CHROME_BIN||(process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':'google-chrome');

export function startChrome(profile){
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
 return {page,stderr:()=>stderr.trim(),close:async()=>{child.kill();await stopped;}};

 async function page(){
  // Allow for a cold process start. Later commands use the shorter RPC deadline.
  await call('Browser.getVersion',{},undefined,30000);
  const {targetId}=await call('Target.createTarget',{url:'about:blank'});
  const {sessionId}=await call('Target.attachToTarget',{targetId,flatten:true});
  const send=(method,params,timeout)=>call(method,params,sessionId,timeout);
  const exceptions=[];
  events.on('Runtime.exceptionThrown',({exceptionDetails},session)=>{
   if(session===sessionId)exceptions.push(exceptionDetails);
  });
  const evaluate=async(expression,timeout)=>{
   const result=await send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true},timeout);
   if(result.exceptionDetails)throw Error(JSON.stringify(result.exceptionDetails));
   return result.result.value;
  };
  await send('Runtime.enable');
  await send('Page.enable');
  await send('Page.setLifecycleEventsEnabled',{enabled:true});

  async function waitForDocument(url,start){
   // Subscribe before the command so early events are queued.
   const lifecycle=on(events,'Page.lifecycleEvent',{signal:AbortSignal.timeout(10000)});
   try{
    const matches=await start();
    for await(const [event,session] of lifecycle){
     if(session===sessionId&&event.name==='DOMContentLoaded'&&matches(event))return;
    }
   }catch(error){
    if(error.name==='AbortError')throw Error(`Timed out waiting for DOMContentLoaded at ${url}`,{cause:error});
    throw error;
   }finally{await lifecycle.return();}
  }
  async function navigate(url){
   await waitForDocument(url,async()=>{
    const {frameId,loaderId,errorText}=await send('Page.navigate',{url});
    assert.ok(loaderId&&!errorText,`Navigation failed for ${url}: ${errorText||'no document loader'}`);
    return event=>event.frameId===frameId&&event.loaderId===loaderId;
   });
  }
  async function reload(){
   const {frameTree:{frame}}=await send('Page.getFrameTree');
   await waitForDocument(frame.url,async()=>{
    await send('Page.reload',{ignoreCache:true});
    return event=>event.frameId===frame.id&&event.loaderId!==frame.loaderId;
   });
  }
  return {call:send,evaluate,navigate,reload,exceptions};
 }
}
