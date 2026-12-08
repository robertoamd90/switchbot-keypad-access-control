#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Long-duration soak on one bench board: ordinary use, sampled every minute.

Usage: soak.py IP HOURS [URL]
Adds one marked synthetic HTTPS GET action to a harmless endpoint (default: the
bench ntfy health endpoint, R6) and removes it at the end. Never runs existing
actions. Load per cycle: an HTTPS Manual Test of the synthetic action every
30 s, status/live reads every 5 s, a page's reads every 20 s, and a save that
renames the synthetic action every 30 minutes. Each minute appends one sample
(heap, largest block, minimum, boot ID, allocation failures, HTTPS and MQTT
counters) to soak-<IP>-<start>.jsonl. Create the file named by SOAK_STOP to end
early. Stops on its own if the boot ID changes.
"""
import http.client, json, os, sys, time

IP, HOURS = sys.argv[1], float(sys.argv[2])
URL = sys.argv[3] if len(sys.argv) > 3 else 'https://ntfy.roblab.uk/v1/health'
MARK = 'Soak synthetic'
STOP = os.environ.get('SOAK_STOP', '/nonexistent')


def req(method, path, body=None, timeout=30):
    c = http.client.HTTPConnection(IP, 80, timeout=timeout)
    try:
        data = json.dumps(body).encode() if body is not None else None
        c.request(method, path, body=data, headers={'Content-Type': 'application/json'} if data else {})
        r = c.getresponse(); raw = r.read()
        try: return r.status, json.loads(raw)
        except ValueError: return r.status, raw[:200].decode(errors='replace')
    except Exception as e:
        return 0, repr(e)
    finally:
        c.close()


def get(path):
    # The UI retries a 503 read (TLS session running) 20 times, 1.5 s apart.
    for _ in range(21):
        code, out = req('GET', path)
        if code != 503: return code, out
        time.sleep(1.5)
    return code, out


def status():
    return get('/api/access/status')[1]


def action(name, action_id=0):
    for _ in range(10):
        code, out = req('POST', '/api/access', {
            'op': 'action', 'revision': status()['revision'], 'id': action_id, 'name': name, 'enabled': True,
            'kind': 'http', 'url': URL, 'headers': '', 'body': '', 'method': 'GET', 'timeout_ms': 5000,
            'escape_mode': 'text', 'auth_mode': 'none'})
        if code == 200: return True
        time.sleep(2)
    return False


def synthetic():
    return [a for a in get('/api/access/config')[1]['actions'] if a['name'].startswith(MARK)]


def main():
    assert not synthetic(), 'a synthetic soak action already exists'
    assert action(f'{MARK} 0'), 'could not add the synthetic action'
    test_id = synthetic()[0]['id']
    start = time.time(); end = start + HOURS * 3600
    out = open(f'soak-{IP}-{int(start)}.jsonl', 'a')
    first = status(); boot = first['boot_id']; counts = {'reads': 0, 'read_errors': 0, 'tests': 0,
                                                         'test_errors': 0, 'saves': 0, 'save_errors': 0}
    tick = 0
    try:
        while time.time() < end and not os.path.exists(STOP):
            if tick % 30 == 0:
                code, _ = req('POST', '/api/actions/test', {'id': test_id, 'revision': status()['revision'], 'confirm': True})
                counts['tests'] += 1; counts['test_errors'] += code != 200
                time.sleep(0.3)
            paths = ['/api/status', '/api/access/live'] + (['/api/access', '/api/keypad', '/api/history'] if tick % 20 == 0 else [])
            for p in paths:
                code, _ = get(p); counts['reads'] += 1; counts['read_errors'] += code != 200
            if tick and tick % 1800 == 0:
                ok = action(f'{MARK} {tick // 1800}', test_id); counts['saves'] += 1; counts['save_errors'] += not ok
            if tick % 60 == 0:
                s = status(); r = get('/api/system')[1].get('resources', {})
                row = {'t_min': round((time.time() - start) / 60, 1), 'free': s['free_heap'], 'largest': s['largest_free_block'],
                       'min': s['minimum_free_heap'], 'boot_changed': s['boot_id'] != boot,
                       'alloc_failures': r.get('alloc_failures'), 'mqtt': s.get('mqtt_status'),
                       'https': {k: s['http'][k] for k in ('submitted', 'responses', 'failed', 'dropped')}, **counts}
                out.write(json.dumps(row) + '\n'); out.flush()
                if row['boot_changed']: break
            time.sleep(5); tick += 5
    finally:
        for a in synthetic():
            for _ in range(10):
                if req('POST', '/api/access', {'op': 'delete_action', 'revision': status()['revision'], 'id': a['id']})[0] == 200: break
                time.sleep(2)
        out.close()
        print('removed synthetic actions; remaining:', [a['name'] for a in synthetic()])


if __name__ == '__main__':
    main()
