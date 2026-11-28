#!/usr/bin/env python3
"""Package private local ESP Web Tools artifacts by SoC/layout, never board pins.
No release, Pages deployment, flash read or device operation is performed.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile
root=Path(__file__).resolve().parents[1]
pin=json.loads((root/'config/toolchain.json').read_text())
identity=hashlib.sha256(str(root).encode()).hexdigest()[:16]
base=Path(os.environ.get('SKAC_BUILD_ROOT',str(Path(tempfile.gettempdir())/'skac-builds'))).resolve()/identity/pin['profile']
output=root/'build/installer';output.mkdir(parents=True,exist_ok=True)
manifest={'name':'SwitchBot Keypad Access Control','version':None,'new_install_prompt_erase':True,'new_install_improv_wait_time':0,'builds':[]}
checksums={}
for target,family in [('esp32','ESP32'),('esp32c3','ESP32-C3')]:
 build=base/target/'build';description=json.loads((build/'project_description.json').read_text());version=description['project_version']
 if not version.endswith('+'+pin['profile']):raise SystemExit('Rebuild '+target+' with the current layout-tagged firmware before packaging')
 if manifest['version'] not in (None,version):raise SystemExit('Target firmware versions differ')
 manifest['version']=version
 arguments=json.loads((build/'flasher_args.json').read_text());flash=arguments['flash_files'];parts=[]
 settings=arguments['flash_settings'];header=(build/'bootloader/bootloader.bin').read_bytes()[:4]
 frequency={'40m':0,'80m':15}.get(settings.get('flash_freq'))
 if settings.get('flash_mode')!='dio' or settings.get('flash_size')!='4MB' or frequency is None or header[2]!=2 or header[3]!=(0x20|frequency):raise SystemExit('Bootloader header does not match the reviewed DIO/4MB flash profile')
 allowed={'bootloader.bin','partition-table.bin','ota_data_initial.bin','skac.bin'}
 seen=set()
 for offset,name in flash.items():
  source=(build/name).resolve()
  if source.name not in allowed or not source.is_relative_to(build):raise SystemExit('Unexpected flash input; refusing to package '+source.name)
  seen.add(source.name);destination=output/'firmware'/target/source.name;destination.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(source,destination)
  path=destination.relative_to(output).as_posix();parts.append({'path':path,'offset':int(offset,0)});checksums[path]=hashlib.sha256(destination.read_bytes()).hexdigest()
 if seen!=allowed:raise SystemExit('Missing flash inputs for '+target)
 manifest['builds'].append({'chipFamily':family,'improv':False,'parts':sorted(parts,key=lambda part:part['offset'])})
for name in ['index.html','styles.css','app.js']:shutil.copy2(root/'site'/name,output/name)
(output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n');(output/'sha256.json').write_text(json.dumps(checksums,indent=2)+'\n')
print('Private installer generated at '+str(output))
print('Serve locally: python3 -m http.server 8080 --bind 127.0.0.1 --directory build/installer')
