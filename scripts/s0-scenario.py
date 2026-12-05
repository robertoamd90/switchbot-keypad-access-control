#!/usr/bin/env python3
"""S0 partial acceptance scenario (no keypad presses, no SwitchBot login).

Adds only marked synthetic items: HTTPS GET actions to a harmless endpoint and credentials
with nonexistent references mapped to the first synthetic action. Never runs
existing actions. `cleanup` removes every synthetic item by its marker.
Usage: s0-scenario.py IP populate|run|cleanup [iterations] [per-event access path]
The default per-event read /api/access models the pre-S1a UI; pass /api/access/live
to model the S1a UI.
"""
import json, os, sys, threading, time, http.client
from concurrent.futures import ThreadPoolExecutor

IP = sys.argv[1]; CMD = sys.argv[2]
ACCESS_PATH = sys.argv[4] if len(sys.argv) > 4 else '/api/access'
# Isolation switches for low-water investigation: S0_READS=0 skips the three
# parallel reads, S0_TEST=0 skips the HTTPS Manual Test, S0_SAVES=0 skips saves.
READS, TEST, SAVES = (os.environ.get(k, '1') != '0' for k in ('S0_READS', 'S0_TEST', 'S0_SAVES'))
# Acceptance duration: S0_PERIOD seconds between events, S0_IDLE seconds idle before the final sample.
PERIOD, IDLE = float(os.environ.get('S0_PERIOD', '1.0')), float(os.environ.get('S0_IDLE', '60'))
MARK = 'S0 synthetic'
# example.com chains to SSL.com TLS ECC Root CA 2022, which failed on device with
# the pinned bundle; Google generate_204 also failed on the bench network (cause
# not isolated: bundle or outbound filtering).
# An unauthenticated GET to the SwitchBot account host (already required for
# login) completes a real TLS handshake and returns an HTTP error status.
URL = 'https://account.api.switchbot.net/'
REF0 = 900000

def req(method, path, body=None, timeout=20):
    c = http.client.HTTPConnection(IP, 80, timeout=timeout)
    try:
        data = json.dumps(body).encode() if body is not None else None
        c.request(method, path, body=data, headers={'Content-Type': 'application/json'} if data else {})
        r = c.getresponse(); raw = r.read()
        try: payload = json.loads(raw)
        except Exception: payload = raw[:200].decode(errors='replace')
        return r.status, payload
    except Exception as e:
        return 0, repr(e)
    finally:
        c.close()

READ_REFUSALS = [0]
def get_retry(path):
    # Same policy as the UI: a 503 read (HTTPS action running) is retried 20 times, 1.5 s apart.
    for attempt in range(21):
        code, out = req('GET', path, None, 30)
        if code != 503 or attempt == 20: return code, out
        READ_REFUSALS[0] += 1; time.sleep(1.5)

def status():
    return req('GET', '/api/access/status')[1]

def edit(op):
    for _ in range(5):
        op['revision'] = status()['revision']
        code, out = req('POST', '/api/access', op)
        if code == 200: return out
        if code != 409: raise SystemExit(f'{op["op"]} failed {code}: {out}')
    raise SystemExit('revision conflict persisted')

def label(kind, n):
    return f'{MARK} {kind} {n:03d} '.ljust(47, 'x')

def config():
    return req('GET', '/api/access/config', timeout=30)[1]

def populate():
    s = status(); cap = s['capacity']
    kp = req('GET', '/api/keypad')[1]
    mac, gen = kp['paired_address'], kp['generation']
    n = 0
    while status()['usage']['actions'] < cap['actions']:
        edit({'op': 'action', 'id': 0, 'name': label('action', n), 'enabled': True, 'kind': 'http',
              'url': f'{URL}?s0={n}', 'headers': '', 'body': '', 'method': 'GET',
              'timeout_ms': 5000, 'escape_mode': 'text', 'auth_mode': 'none'})
        n += 1
    first = min(a['id'] for a in config()['actions'] if a['name'].startswith(MARK))
    i = 0
    while status()['usage']['credentials'] < cap['credentials']:
        edit({'op': 'credential', 'keypad': mac, 'generation': gen, 'method': 'PIN',
              'reference': REF0 + i, 'name': label('credential', i), 'enabled': True, 'actions': [first]})
        i += 1
        if i % 16 == 0: print('credentials', status()['usage'], flush=True)
    print('populated', status()['usage'], 'synthetic actions', n, 'credentials', i)

def cleanup():
    c = config()
    for cr in c.get('credentials', []):
        if cr.get('name', '').startswith(MARK):
            edit({'op': 'delete_credential', 'keypad': cr['keypad'], 'generation': cr['generation'],
                  'method': cr['method'], 'reference': cr['reference']})
    for a in config()['actions']:
        if a['name'].startswith(MARK):
            edit({'op': 'delete_action', 'id': a['id']})
    print('cleaned', status()['usage'])

def resources():
    return req('GET', '/api/system')[1].get('resources')

def run(iterations):
    c = config()
    synth = [a for a in c['actions'] if a['name'].startswith(MARK)]
    creds = [cr for cr in c['credentials'] if cr.get('name', '').startswith(MARK)]
    assert synth and creds, 'populate first'
    test_id = synth[0]['id']
    if not synth[0].get('url', URL).startswith(URL):
        edit({'op': 'action', 'id': test_id, 'name': synth[0]['name'], 'enabled': True, 'kind': 'http',
              'url': URL, 'headers': '', 'body': '', 'method': 'GET', 'timeout_ms': 5000,
              'escape_mode': 'text', 'auth_mode': 'none'})
    stop = threading.Event(); sse = {'bytes': 0, 'error': None}
    def sse_reader():
        try:
            conn = http.client.HTTPConnection(IP, 80, timeout=60)
            conn.request('GET', '/api/console/stream'); r = conn.getresponse()
            while not stop.is_set():
                chunk = r.read1(512) if hasattr(r, 'read1') else r.read(64)
                if not chunk: break
                sse['bytes'] += len(chunk)
        except Exception as e:
            sse['error'] = repr(e)
    threading.Thread(target=sse_reader, daemon=True).start()
    log = []; start_time = time.time()
    start = status(); print('start', {k: start[k] for k in ('boot_id', 'free_heap', 'largest_free_block', 'minimum_free_heap')})
    idle = [status() for _ in range(5) if not time.sleep(1)]
    with ThreadPoolExecutor(6) as pool:
        for it in range(iterations):
            rev = status()['revision']
            jobs = {'test': pool.submit(req, 'POST', '/api/actions/test', {'id': test_id, 'revision': rev, 'confirm': True}, 30)} if TEST else {}
            time.sleep(0.2)  # let the TLS handshake start before the web burst
            for p in (ACCESS_PATH, '/api/keypad', '/api/history') if READS else ():
                jobs[p] = pool.submit(get_retry, p)
            save_op = None; retry_attempts = None
            if SAVES and it % 10 == 9:
                cr = creds[it % len(creds)]
                save_op = {'op': 'credential', 'revision': rev,
                    'keypad': cr['keypad'], 'generation': cr['generation'], 'method': cr['method'],
                    'reference': cr['reference'], 'name': label('credential', cr['reference'] - REF0)[:-1] + str(it % 10),
                    'enabled': True, 'actions': [test_id]}
                jobs['save'] = pool.submit(req, 'POST', '/api/access', dict(save_op), 30)
            res = {k: (f.result()[0], f.result()[1] if f.result()[0] != 200 else None) for k, f in jobs.items()}
            if save_op and res['save'][0] != 200:
                # Criterion 6: a refused save must succeed on retry (2 s apart, at most 10).
                for attempt in range(10):
                    time.sleep(2)
                    save_op['revision'] = status()['revision']
                    code, out = req('POST', '/api/access', dict(save_op), 30)
                    if code == 200: break
                res['save_retry'] = (code, None if code == 200 else out)
                retry_attempts = attempt + 1
            s = status()
            row = {'it': it, 'retry_attempts': retry_attempts, 'free': s.get('free_heap'), 'largest': s.get('largest_free_block'),
                   'min': s.get('minimum_free_heap'), 'boot': s.get('boot_id'),
                   'codes': {k: v[0] for k, v in res.items()},
                   'errors': {k: v[1] for k, v in res.items() if v[0] != 200}}
            log.append(row)
            if it % 10 == 0 or row['errors']: print(json.dumps(row), flush=True)
            time.sleep(PERIOD)
    stop.set()
    time.sleep(IDLE)
    end = status(); res_end = resources()
    summary = {'iterations': iterations, 'switches': {'reads': READS, 'test': TEST, 'saves': SAVES, 'period_s': PERIOD, 'idle_s': IDLE}, 'started': start_time, 'ended': time.time(), 'boot_changed': end['boot_id'] != start['boot_id'],
               'min_free_heap_since_boot': end['minimum_free_heap'],
               'idle_free_before': round(sum(i['free_heap'] for i in idle) / len(idle)),
               'idle_free_after': end['free_heap'], 'idle_largest_after': end['largest_free_block'],
               'lowest_sampled_largest': min(r['largest'] or 0 for r in log),
               'access_path': ACCESS_PATH,
               'failures_by_request': {k: sum(1 for r in log if r['codes'].get(k, 200) != 200) for k in ('test', ACCESS_PATH, '/api/keypad', '/api/history', 'save', 'save_retry')},
               'save_retry_attempts': [r['retry_attempts'] for r in log if r.get('retry_attempts')],
               'read_refusals_retried': READ_REFUSALS[0], 'sse_bytes': sse['bytes'], 'sse_error': sse['error'], 'http': end.get('http'), 'resources': res_end}
    print('SUMMARY', json.dumps(summary, indent=1))
    json.dump({'log': log, 'summary': summary}, open(f's0-run-{IP}-{int(time.time())}.json', 'w'))

{'populate': populate, 'cleanup': cleanup}.get(CMD, lambda: run(int(sys.argv[3]) if len(sys.argv) > 3 else 100))()
