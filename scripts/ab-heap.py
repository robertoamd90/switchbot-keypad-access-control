#!/usr/bin/env python3
"""Repeatable A/B heap comparison of prebuilt images on one prepared bench board.

Usage: ab-heap.py IP OUT_DIR ORDER LABEL=BUILD_DIR [LABEL=BUILD_DIR ...]
  ORDER is a comma list of labels, e.g. B,N,N,B,B,N,N,B (balances drift).
  Env: AB_ITERATIONS (10), AB_BOOT_WAIT (90), S0_PULSE, S0_URL as for s0-scenario.py.
The board must already be populated and prepared with s0-scenario.py; restore it
afterwards. Each run: application-only OTA of the image, boot wait, idle sample,
then the s0-scenario realistic workload (18 s period, 30 s idle) while a 1 Hz
sampler records heap and work counters from /api/access/status. Per-run JSON plus
a summary table are written to OUT_DIR."""
import json, os, statistics, subprocess, sys, threading, time, urllib.request
from pathlib import Path

IP, OUT, ORDER = sys.argv[1], Path(sys.argv[2]), sys.argv[3].split(',')
IMAGES = dict(a.split('=', 1) for a in sys.argv[4:])
ROOT = Path(__file__).resolve().parents[1]
ITER = int(os.environ.get('AB_ITERATIONS', '10')); BOOT_WAIT = float(os.environ.get('AB_BOOT_WAIT', '90'))
OUT.mkdir(parents=True, exist_ok=True)

def get(path):
    with urllib.request.urlopen(f'http://{IP}{path}', timeout=10) as r: return json.load(r)

def counters(s):
    return {'sequence': s['sequence'], 'http': {k: s['http'][k] for k in ('queued', 'submitted', 'responses', 'failed', 'dropped')},
            'mqtt': {k: s['mqtt'][k] for k in ('queued', 'submitted', 'dropped')}}

def delta(a, b):
    return {k: (delta(a[k], b[k]) if isinstance(a[k], dict) else b[k] - a[k]) for k in a}

results = []
for n, label in enumerate(ORDER):
    build = IMAGES[label]
    subprocess.run([sys.executable, str(ROOT / 'scripts/ota-update.py'), IP, build, '--same'], check=True)
    time.sleep(BOOT_WAIT)
    system = get('/api/system')
    idle = [get('/api/access/status') for _ in range(3)]
    samples, stop = [], threading.Event()
    def sampler():
        while not stop.is_set():
            t = time.time()
            try:
                s = get('/api/access/status')
                samples.append({'t': round(t, 2), 'free': s['free_heap'], 'largest': s['largest_free_block'], 'min': s['minimum_free_heap']})
            except Exception as e:
                samples.append({'t': round(t, 2), 'error': repr(e)})
            stop.wait(max(0.0, 1.0 - (time.time() - t)))
    c0 = counters(idle[-1])
    run_dir = OUT / f'run-{n + 1}-{label}'; run_dir.mkdir(exist_ok=True)
    th = threading.Thread(target=sampler, daemon=True); th.start()
    env = dict(os.environ, S0_PERIOD='18', S0_IDLE='30')
    with open(run_dir / 'scenario.out', 'w') as log:
        subprocess.run([sys.executable, str(ROOT / 'scripts/s0-scenario.py'), IP, 'run', str(ITER)], cwd=run_dir, env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
    stop.set(); th.join()
    end = get('/api/access/status'); res = get('/api/system').get('resources', {})
    summary = json.load(open(sorted(run_dir.glob('s0-run-*.json'))[-1]))['summary']
    ok = [s for s in samples if 'free' in s]
    r = {'run': n + 1, 'label': label, 'elf': system.get('app_elf_sha256', '')[:12], 'running_offset': system.get('running_offset'),
         'idle': {k: idle[-1][k] for k in ('free_heap', 'largest_free_block', 'minimum_free_heap')},
         'min_since_boot': end['minimum_free_heap'], 'lowest_sampled_free': min(s['free'] for s in ok),
         'lowest_sampled_largest': min(s['largest'] for s in ok), 'median_sampled_largest': statistics.median(s['largest'] for s in ok),
         'samples': len(ok), 'sample_errors': len(samples) - len(ok),
         'work': {**delta(c0, counters(end)), 'failures_by_request': summary['failures_by_request'],
                  'read_refusals_retried': summary['read_refusals_retried'], 'sse_bytes': summary['sse_bytes'], 'https_scenario': summary.get('https')},
         'alloc_failures': res.get('alloc_failures'), 'alloc_failures_local': res.get('alloc_failures_local'),
         'stack_unused_min': res.get('stack_unused_min')}
    json.dump({**r, 'sample_series': samples}, open(run_dir / 'ab-run.json', 'w'), indent=1)
    results.append(r)
    print(json.dumps({k: r[k] for k in ('run', 'label', 'elf', 'min_since_boot', 'lowest_sampled_largest', 'median_sampled_largest', 'work', 'alloc_failures')}), flush=True)

json.dump(results, open(OUT / 'ab-summary.json', 'w'), indent=1)
print('\nlabel  run  min_since_boot  lowest_free  lowest_largest  median_largest  events  https_resp  mqtt_sub  refusals  alloc_fail')
for r in results:
    w = r['work']
    print(f"{r['label']:5} {r['run']:4} {r['min_since_boot']:15} {r['lowest_sampled_free']:12} {r['lowest_sampled_largest']:15} {r['median_sampled_largest']:15} "
          f"{w['sequence']:7} {w['http']['responses']:11} {w['mqtt']['submitted']:9} {w['read_refusals_retried']:9} {r['alloc_failures']:10}")
