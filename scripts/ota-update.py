#!/usr/bin/env python3
"""Application-only OTA for an authorized bench controller, preserving settings.

Reads /api/system.running_offset first (AGENTS.md), uploads skac.bin to the
inactive slot, waits for the new ELF digest and prints a nonsecret settings
summary for before/after comparison. Never erases NVS or uses flash offsets.
Usage: ota-update.py IP BUILD_DIR [--same|--format-change]   (BUILD_DIR contains skac.bin and skac.elf, or a sealed candidate's build.json)
--same re-installs the running ELF, used only as a settings-preserving reboot.
--format-change expects the access profile to fail closed (pre-release format
change, ADR-042) and checks only that the keypad association is unchanged.
"""
import hashlib, json, sys, time, urllib.error, urllib.request
from pathlib import Path

ip, build = sys.argv[1], Path(sys.argv[2]); same = '--same' in sys.argv[3:]; format_change = '--format-change' in sys.argv[3:]
image = (build / 'skac.bin').read_bytes()
# A sealed local-CI candidate has no ELF: its build.json records the digest.
want = (hashlib.sha256((build / 'skac.elf').read_bytes()).hexdigest() if (build / 'skac.elf').exists()
        else json.loads((build / 'build.json').read_text())['app_elf_sha256'])

def get(path, timeout=5):
    for attempt in range(10):  # heavy reads return 503 while an HTTPS action runs
        try:
            return json.load(urllib.request.urlopen(f'http://{ip}{path}', timeout=timeout))
        except urllib.error.HTTPError as e:
            if e.code != 503 or attempt == 9: raise
            time.sleep(1.5)

def summary():
    s = get('/api/access/status'); k = get('/api/keypad')
    return {'revision': s['revision'], 'usage': s['usage'], 'mqtt': s.get('mqtt_status'),
            'storage_error': s.get('storage_error'), 'keypad': (k.get('paired_address'), k.get('generation'))}

before_sys = get('/api/system'); before = summary()
print('before', before_sys['running_offset'], before_sys['app_elf_sha256'][:12], before)
if before_sys['app_elf_sha256'] == want and not same:
    sys.exit('already running this ELF')
request = urllib.request.Request(f'http://{ip}/api/system/update', data=image,
                                 headers={'Content-Type': 'application/octet-stream'})
print(urllib.request.urlopen(request, timeout=180).read().decode())
time.sleep(8)
for _ in range(60):
    try:
        now = get('/api/system', 3)
        if now['app_elf_sha256'] == want and now['running_offset'] != before_sys['running_offset']:
            break
    except Exception:
        pass
    time.sleep(3)
else:
    sys.exit('controller did not report the new ELF digest')
after = summary()
print('after', now['running_offset'], now['ota_state'], want[:12], after)
if format_change:
    if after['keypad'] != before['keypad']:
        sys.exit('keypad association changed across OTA')
elif {k: v for k, v in after.items() if k != 'mqtt'} != {k: v for k, v in before.items() if k != 'mqtt'}:
    sys.exit('settings summary changed across OTA')
