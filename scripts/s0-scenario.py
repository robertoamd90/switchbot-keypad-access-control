#!/usr/bin/env python3
"""S0 acceptance scenario.

Adds only marked synthetic items: HTTPS GET actions to a harmless endpoint, profiles of
synthetic actions, and credentials with nonexistent references mapped to the first
synthetic profile. Never runs
existing actions. `cleanup` removes every synthetic item by its marker.
Usage: s0-scenario.py IP populate|run|cleanup [iterations] [per-event access path]
       s0-scenario.py IP prepare|restore|verify|ui [seconds]
prepare snapshots the original configuration to build/acceptance/ (never overwritten),
turns three synthetic actions into HTTPS GET, GPIO pulse and MQTT publish, suspends
every keypad (real presses are recorded but run nothing, so tests stay isolated from
ordinary keypad use) and enables configured MQTT. restore undoes this, removes every
synthetic item and runs verify. ui measures read latency
under ordinary use (one HTTPS Manual Test every 30 s).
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
URL = os.environ.get('S0_URL', 'https://account.api.switchbot.net/')
# Every PULSE-th event also runs the synthetic GPIO pulse and MQTT actions as Manual Tests (0 = off).
PULSE = int(os.environ.get('S0_PULSE', '0'))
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
        st = status(); op['revision'] = st['revision']
        if op['op'] == 'credential': op['consumed'] = st.get('consumed', 0)  # Phase B stale-editor token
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
    # Worst case: four schedules of four windows with maximum-length names.
    # Only free slots: an administrator's schedule or profile is never overwritten.
    used = {v['slot'] for v in config().get('schedules', [])}
    for slot in sorted({1, 2, 3, 4} - used):
        edit({'op': 'schedule', 'slot': slot, 'name': f'{MARK} sched {slot}'.ljust(23, 'x'),
              'windows': [{'days': 127, 'start': 60 * w, 'end': 60 * w + 30} for w in range(4)]})
    # ADR-045 worst case: every free profile slot with four synthetic actions,
    # a maximum-length name and a synthetic schedule.
    synth = sorted(a['id'] for a in config()['actions'] if a['name'].startswith(MARK))
    sched = min((v['slot'] for v in config()['schedules'] if v['name'].startswith(MARK)), default=0)
    p = 0
    while status()['usage']['profiles'] < cap['profiles']:
        ids = [synth[(4 * p + k) % len(synth)] for k in range(4)]
        edit({'op': 'profile', 'slot': 0, 'name': f'{MARK} p{p:02d}'.ljust(23, 'x'), 'actions': ids,
              'conditions': ['ok', 'ko', 'always', 'ok'], 'schedule': sched})
        p += 1
    first = min(v['slot'] for v in config()['profiles'] if v['name'].startswith(MARK))
    i = 0
    while status()['usage']['credentials'] < cap['credentials']:
        edit({'op': 'credential', 'keypad': mac, 'generation': gen, 'method': 'PIN',
              'reference': REF0 + i, 'name': label('credential', i), 'enabled': True, 'profile': first})
        i += 1
        if i % 16 == 0: print('credentials', status()['usage'], flush=True)
    print('populated', status()['usage'], 'synthetic actions', n, 'profiles', p, 'credentials', i, 'synthetic schedules', 4 - len(used))

def cleanup():
    c = config()
    for cr in c.get('credentials', []):
        if cr.get('name', '').startswith(MARK):
            edit({'op': 'delete_credential', 'keypad': cr['keypad'], 'generation': cr['generation'],
                  'method': cr['method'], 'reference': cr['reference']})
    for v in config().get('profiles', []):
        if v['name'].startswith(MARK):
            edit({'op': 'delete_profile', 'slot': v['slot']})
    for a in config()['actions']:
        if a['name'].startswith(MARK):
            edit({'op': 'delete_action', 'id': a['id']})
    for v in config().get('schedules', []):
        if v['name'].startswith(MARK):
            edit({'op': 'delete_schedule', 'slot': v['slot']})
    print('cleaned', status()['usage'])

def resources():
    return req('GET', '/api/system')[1].get('resources')

def run(iterations):
    c = config()
    synth = [a for a in c['actions'] if a['name'].startswith(MARK)]
    creds = [cr for cr in c['credentials'] if cr.get('name', '').startswith(MARK)]
    assert synth and creds, 'populate first'
    test_id = synth[0]['id']
    pulse_id = next((a['id'] for a in synth if a.get('kind') == 'pulse'), None)
    mqtt_id = next((a['id'] for a in synth if a.get('kind') == 'mqtt'), None)
    assert pulse_id or not PULSE, 'prepare first'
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
            if os.path.exists(os.environ.get('S0_STOP', '/nonexistent')): iterations = it; break
            rev = status()['revision']
            jobs = {'test': pool.submit(req, 'POST', '/api/actions/test', {'id': test_id, 'revision': rev, 'confirm': True}, 30)} if TEST else {}
            if PULSE and it % PULSE == 0:
                jobs['pulse'] = pool.submit(req, 'POST', '/api/actions/test', {'id': pulse_id, 'revision': rev, 'confirm': True}, 30)
                if mqtt_id: jobs['mqtt'] = pool.submit(req, 'POST', '/api/actions/test', {'id': mqtt_id, 'revision': rev, 'confirm': True}, 30)
            time.sleep(0.2)  # let the TLS handshake start before the web burst
            for p in (ACCESS_PATH, '/api/keypad', '/api/history') if READS else ():
                jobs[p] = pool.submit(get_retry, p)
            save_op = None; retry_attempts = None
            if SAVES and it % 10 == 9:
                cr = creds[it % len(creds)]
                save_op = {'op': 'credential', 'revision': rev, 'consumed': status().get('consumed', 0),
                    'keypad': cr['keypad'], 'generation': cr['generation'], 'method': cr['method'],
                    'reference': cr['reference'], 'name': label('credential', cr['reference'] - REF0)[:-1] + str(it % 10),
                    'enabled': True, 'profile': cr['profile']}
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
    load_end = status()  # contiguous block right at the end of the load, before the idle period
    time.sleep(IDLE)
    end = status(); res_end = resources()
    summary = {'iterations': iterations, 'switches': {'reads': READS, 'test': TEST, 'saves': SAVES, 'period_s': PERIOD, 'idle_s': IDLE}, 'started': start_time, 'ended': time.time(), 'boot_changed': end['boot_id'] != start['boot_id'],
               'min_free_heap_since_boot': end['minimum_free_heap'],
               'idle_free_before': round(sum(i['free_heap'] for i in idle) / len(idle)),
               'idle_free_after': end['free_heap'], 'idle_largest_after': end['largest_free_block'],
               'lowest_sampled_largest': min(r['largest'] or 0 for r in log),
               'end_of_load': {k: load_end[k] for k in ('free_heap', 'largest_free_block', 'minimum_free_heap')},
               'access_path': ACCESS_PATH,
               'failures_by_request': {k: sum(1 for r in log if r['codes'].get(k, 200) != 200) for k in ('test', ACCESS_PATH, '/api/keypad', '/api/history', 'save', 'save_retry')},
               'save_retry_attempts': [r['retry_attempts'] for r in log if r.get('retry_attempts')],
               'https': {k: end['http'][k] - start['http'][k] for k in ('submitted', 'responses', 'failed', 'dropped')}, 'mqtt': end.get('mqtt_status'),
               'read_refusals_retried': READ_REFUSALS[0], 'sse_bytes': sse['bytes'], 'sse_error': sse['error'], 'http': end.get('http'), 'resources': res_end}
    print('SUMMARY', json.dumps(summary, indent=1))
    json.dump({'log': log, 'summary': summary}, open(f's0-run-{IP}-{int(time.time())}.json', 'w'))

SNAP = f'build/acceptance/original-{IP}.json'
def KEEP(c):
    return {k: v for k, v in c.items() if k != 'revision'}

def original(c):
    c = KEEP(c)
    c['actions'] = [a for a in c['actions'] if not a['name'].startswith(MARK)]
    c['schedules'] = [v for v in c['schedules'] if not v['name'].startswith(MARK)]
    c['profiles'] = [v for v in c['profiles'] if not v['name'].startswith(MARK)]
    c['credentials'] = [x for x in c['credentials'] if not x.get('name', '').startswith(MARK)]
    return c

def mqtt_view():
    return {k: v for k, v in req('GET', '/api/mqtt/config')[1].items() if k != 'status'}

def mqtt_set(m, enabled):
    code, out = req('POST', '/api/mqtt/config', {'enabled': enabled, 'host': m['host'], 'port': m['port'],
                                                 'username': m['username'], 'tls': m['tls']})
    assert code == 200, (code, out)

def details_hash(c):
    # HTTP request details can hold private data: keep only a digest.
    import hashlib
    out = {}
    for a in c['actions']:
        if a['kind'] == 'http':
            d = req('POST', '/api/actions/details', {'id': a['id'], 'revision': c['revision']})[1]
            out[str(a['id'])] = hashlib.sha256(json.dumps({k: v for k, v in d.items() if k != 'revision'}, sort_keys=True).encode()).hexdigest()
    return out

def prepare():
    c = config()
    if not os.path.exists(SNAP):
        os.makedirs(os.path.dirname(SNAP), exist_ok=True)
        orig = original(c)
        json.dump({'config': orig, 'mqtt': mqtt_view(), 'http_details': details_hash({**orig, 'revision': c['revision']})}, open(SNAP, 'w'))
    snap = json.load(open(SNAP))
    s = sorted((a for a in c['actions'] if a['name'].startswith(MARK)), key=lambda a: a['id'])
    out = c['outputs'][0]['name']
    edit({'op': 'action', 'id': s[0]['id'], 'name': s[0]['name'], 'enabled': True, 'kind': 'http', 'url': URL, 'headers': '',
          'body': '', 'method': 'GET', 'timeout_ms': 5000, 'escape_mode': 'text', 'auth_mode': 'none'})
    edit({'op': 'action', 'id': s[1]['id'], 'name': f'{MARK} pulse', 'enabled': True, 'kind': 'pulse', 'output': out, 'pulse_ms': 500})
    edit({'op': 'action', 'id': s[2]['id'], 'name': f'{MARK} mqtt', 'enabled': True, 'kind': 'mqtt',
          'topic': 'skac/acceptance/test', 'payload': '${event_id}', 'escape_mode': 'text'})
    for d in c['devices']:
        edit({'op': 'suspend_keypad', 'keypad': d['id'], 'generation': d['generation'], 'suspended': True})
    m = mqtt_view()
    if m['configured'] and not m['enabled']: mqtt_set(m, True)
    print('prepared', [a['id'] for a in s[:3]], 'mqtt', req('GET', '/api/mqtt/config')[1]['status'])

def restore():
    snap = json.load(open(SNAP))
    for d in snap['config']['devices']:
        edit({'op': 'suspend_keypad', 'keypad': d['id'], 'generation': d['generation'], 'suspended': d['suspended']})
    if mqtt_view()['enabled'] != snap['mqtt']['enabled']: mqtt_set(snap['mqtt'], snap['mqtt']['enabled'])
    cleanup(); verify()

def verify():
    snap = json.load(open(SNAP)); c = config()
    checks = {'configuration': KEEP(c) == snap['config'], 'no synthetic items': original(c) == KEEP(c),
              'mqtt settings': mqtt_view() == snap['mqtt'], 'http details': details_hash(c) == snap['http_details']}
    for k, v in KEEP(c).items():
        if v != snap['config'].get(k): print('differs:', k)
    print('verify', checks)
    if not all(checks.values()): raise SystemExit(1)

def ui(seconds):
    # Ordinary use: status/live every 5 s, a page navigation every 20 s, an HTTPS action every 30 s.
    c = config(); test_id = min(a['id'] for a in c['actions'] if a['name'].startswith(MARK))
    h0 = status()['http']; lat = {}; end = time.time() + seconds; t = 0
    def timed(p):
        t0 = time.time(); code, _ = get_retry(p); lat.setdefault(p, []).append((round(time.time() - t0, 3), code))
    while time.time() < end:
        if t % 30 == 0: req('POST', '/api/actions/test', {'id': test_id, 'revision': status()['revision'], 'confirm': True}); time.sleep(0.3)
        for p in ('/api/status', '/api/access/live'): timed(p)
        if t % 20 == 0:
            for p in ('/api/access', '/api/keypad', '/api/history'): timed(p)
        time.sleep(5); t += 5
    h1 = status()['http']
    pct = lambda v, q: sorted(v)[min(len(v) - 1, int(q * len(v)))]
    summary = {'seconds': seconds, 'read_refusals_retried': READ_REFUSALS[0],
               'https': {k: h1[k] - h0[k] for k in ('submitted', 'responses', 'failed', 'dropped')}, 'last_status': h1['last_status'],
               'latency_s': {p: {'n': len(v), 'median': pct([x for x, _ in v], .5), 'p95': pct([x for x, _ in v], .95),
                                 'max': max(x for x, _ in v), 'errors': sum(1 for _, k in v if k != 200)} for p, v in lat.items()},
               'resources': resources()}
    print(json.dumps(summary, indent=1))
    json.dump({'samples': lat, 'summary': summary}, open(f's0-ui-{IP}-{int(time.time())}.json', 'w'))

def pairs(n):
    # R4 probe (ADR-041 B1): two HTTPS Manual Tests back to back, n times. The
    # second request waits in the sequential worker behind the first TLS request.
    c = config(); test_id = min(a['id'] for a in c['actions'] if a['name'].startswith(MARK))
    h0 = status()['http']; codes = []
    for _ in range(n):
        rev = status()['revision']
        for _ in range(2):
            codes.append(req('POST', '/api/actions/test', {'id': test_id, 'revision': rev, 'confirm': True})[0])
        time.sleep(12)
    h1 = status()['http']
    summary = {'pairs': n, 'url': URL, 'test_http_codes': {k: codes.count(k) for k in set(codes)},
               'https': {k: h1[k] - h0[k] for k in ('queued', 'submitted', 'responses', 'failed', 'dropped')},
               'resources': resources()}
    print(json.dumps(summary, indent=1))
    json.dump(summary, open(f's0-pairs-{IP}-{int(time.time())}.json', 'w'))

def saves(n):
    # Save paths under load (B2a). Each save is attempted as soon as an HTTPS
    # Manual Test starts and retried every 0.5 s, so it lands right after the TLS
    # session releases the gate, on the most fragmented heap a save can see. The
    # firmware takes the dense candidate path only if the largest free block is
    # >= sizeof(access_settings_t); the path is inferred from the block sampled
    # just before the accepted attempt (httpd serializes requests).
    c = config(); test_id = min(a['id'] for a in c['actions'] if a['name'].startswith(MARK))
    creds = [x for x in c['credentials'] if x.get('name', '').startswith(MARK)]
    # S0_SAMPLE=1 adds a status sample every second of the idle gap and keeps a
    # timeline of every sample, to place minimum-heap drops in the cycle.
    sample = os.environ.get('S0_SAMPLE') == '1'; t0 = time.time(); timeline = []
    def mark(phase, i, s):
        if sample: timeline.append({'t': round(time.time() - t0, 1), 'i': i, 'phase': phase, 'free': s['free_heap'],
                                    'largest': s['largest_free_block'], 'min': s['minimum_free_heap']})
    st = status(); size = st['sizeof_access_settings']; r0 = resources(); rows = []; mark('start', -1, st)
    for i in range(n):
        cr = creds[i % len(creds)]
        # S0_TEST=0 scopes the measurement to the save path (no TLS session).
        if TEST: req('POST', '/api/actions/test', {'id': test_id, 'revision': status()['revision'], 'confirm': True})
        for attempt in range(60):
            s = status(); mark('retry', i, s)
            op = {'op': 'credential', 'revision': s['revision'], 'consumed': s.get('consumed', 0), **{k: cr[k] for k in ('keypad', 'generation', 'method', 'reference')},
                  'name': label('credential', cr['reference'] - REF0)[:-1] + str(i % 10), 'enabled': True, 'profile': cr['profile']}
            code, out = req('POST', '/api/access', op, 30)
            if code != 503: break
            time.sleep(0.5)
        rows.append({'i': i, 'refused': attempt, 'code': code, 'largest': s['largest_free_block'], 'free': s['free_heap'],
                     'path': 'dense' if s['largest_free_block'] >= size else 'snapshot', 'error': None if code == 200 else out,
                     'revision_advanced': status()['revision'] > s['revision']})
        if not sample: time.sleep(3)
        else:
            for _ in range(3): time.sleep(1); mark('after', i, status())
    end = status(); r1 = resources()
    summary = {'saves': n, 'sizeof_access_settings': size, 'ok': sum(r['code'] == 200 and r['revision_advanced'] for r in rows),
               'by_path': {p: sum(r['path'] == p for r in rows) for p in ('dense', 'snapshot')},
               'failed': [r for r in rows if r['code'] != 200], 'refusals_retried': sum(r['refused'] for r in rows),
               'lowest_largest_at_save': min(r['largest'] for r in rows), 'minimum_free_heap': end['minimum_free_heap'],
               'storage_error': end.get('storage_error'), 'alloc_failures': r1.get('alloc_failures'),
               'alloc_failures_delta': (r1.get('alloc_failures') or 0) - (r0.get('alloc_failures') or 0)}
    if sample:
        drops = [dict(e, prev=p['min']) for p, e in zip(timeline, timeline[1:]) if e['min'] < p['min']]
        summary.update(min_at_start=timeline[0]['min'], min_drops=drops, lowest_sampled_free=min(e['free'] for e in timeline))
    print(json.dumps(summary, indent=1))
    json.dump({'rows': rows, 'summary': summary, 'timeline': timeline}, open(f's0-saves-{IP}-{int(time.time())}.json', 'w'))

{'populate': populate, 'cleanup': cleanup, 'saves': lambda: saves(int(sys.argv[3]) if len(sys.argv) > 3 else 20), 'pairs': lambda: pairs(int(sys.argv[3]) if len(sys.argv) > 3 else 10), 'prepare': prepare, 'restore': restore, 'verify': verify,
 'ui': lambda: ui(int(sys.argv[3]) if len(sys.argv) > 3 else 300)}.get(CMD, lambda: run(int(sys.argv[3]) if len(sys.argv) > 3 else 100))()
