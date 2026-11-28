// SPDX-License-Identifier: GPL-3.0-only
// ESP Web Tools multi-chip manifest approach from the pinned BBB installer.
const status=document.querySelector('#installer-status');
try{
 const response=await fetch('manifest.json',{cache:'no-store'});if(!response.ok)throw Error('Firmware bundle is missing. Generate the installer from completed builds.');
 const manifest=await response.json();document.querySelector('#supported-chips').textContent='Included firmware: '+manifest.builds.map(build=>build.chipFamily).join(', ')+'.';
 status.textContent='Firmware '+manifest.version+' · chip selected automatically over USB';
 const timer=setTimeout(()=>{if(!customElements.get('esp-web-install-button'))status.textContent='Installer component could not load. Check internet access and reload.';},12000);
 customElements.whenDefined('esp-web-install-button').then(()=>clearTimeout(timer));
}catch(error){status.textContent=error.message;}
