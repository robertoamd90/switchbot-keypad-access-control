// SPDX-License-Identifier: GPL-3.0-only
// ESP Web Tools multi-chip manifest approach from the pinned BBB installer.
const status=document.querySelector('#installer-status');
const metadataLine=document.querySelector('#supported-chips');
const otaDownloads=document.querySelector('#ota-downloads');
const safeRelativePath=value=>typeof value==='string'&&!value.startsWith('/')&&!value.split('/').includes('..');

try{
 const response=await fetch('manifest.json',{cache:'no-store'});
 if(!response.ok)throw Error('Firmware bundle is missing. Generate the installer from completed builds.');
 const manifest=await response.json();
 const metadataResponse=await fetch('build-metadata.json',{cache:'no-store'});
 if(!metadataResponse.ok)throw Error('Candidate metadata is missing. Regenerate the complete installer package.');
 const metadata=await metadataResponse.json();
 const targets=metadata.targets&&typeof metadata.targets==='object'?metadata.targets:{};
 const names=Object.keys(targets);
 const qualificationOnly=metadata.qualification_only||[];
 if(qualificationOnly.length){
  document.title='SwitchBot Keypad Access Control — Qualification Installer';
  document.querySelector('#qualification-notice').hidden=false;
  document.querySelector('#beta-target-note').hidden=true;
 }
 metadataLine.textContent='Included firmware: '+(manifest.builds||[]).map(build=>build.chipFamily).join(', ')+'. Layout: '+metadata.layout+'. Source: '+metadata.source_commit+'.';
 for(const target of names){
  const image=targets[target]?.ota_image;
  if(!safeRelativePath(image))continue;
  const item=document.createElement('li');
  const link=document.createElement('a');
  link.href=image;link.download='';link.textContent=target+' application-only image'+
    (qualificationOnly.includes(target)?' (build-qualified)':'');
  item.append(link);otaDownloads.append(item);
 }
 if(!names.length||!otaDownloads.children.length)throw Error('Candidate metadata does not list application-only OTA images.');

 if(!window.isSecureContext){status.textContent='Open this installer through HTTPS or localhost to use USB.';status.dataset.state='insecure';}
 else if(!navigator.serial){status.textContent='USB installation is unavailable in this browser. Use Chrome or Edge on desktop with Web Serial support.';status.dataset.state='unsupported';}
 else{status.textContent='Fresh install ready · firmware '+metadata.version+' · '+metadata.layout;status.dataset.state='ready';}

 const timer=setTimeout(()=>{
  if(!customElements.get('esp-web-install-button')&&status.dataset.state==='ready')status.textContent='Installer component could not load. Check internet access and reload.';
 },12000);
 customElements.whenDefined('esp-web-install-button').then(()=>clearTimeout(timer));
}catch(error){status.textContent=error.message;status.dataset.state='error';}
