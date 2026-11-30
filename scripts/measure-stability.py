#!/usr/bin/env python3
"""Read-only hardware soak. Reports timings and heap counters, never device settings."""
import argparse
import http.client
import json
import time
from concurrent.futures import ThreadPoolExecutor
from urllib.parse import urlsplit

def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('url', help='Controller origin, e.g. http://192.168.4.1')
    parser.add_argument('--samples', type=int, default=12)
    parser.add_argument('--interval', type=float, default=5)
    parser.add_argument('--clients', type=int, choices=(1, 2), default=2)
    args = parser.parse_args()
    origin = urlsplit(args.url)
    if (origin.scheme != 'http' or not origin.hostname or origin.username or origin.password
            or origin.path not in ('', '/') or origin.query or origin.fragment
            or args.samples < 1 or not 0.5 <= args.interval <= 3600):
        parser.error('Provide a local HTTP origin, a positive sample count and a 0.5–3600 s interval.')

    # Separate normal HTTP clients exercise the status and streamed access views.
    paths = ['/api/access/status', '/api/access'][:args.clients]
    sockets = [http.client.HTTPConnection(origin.hostname, origin.port, timeout=8) for _ in paths]
    def sample(i):
        start = time.monotonic()
        conn = sockets[i]
        try:
            conn.request('GET', paths[i])
            response = conn.getresponse()
            if response.status != 200:
                conn.close()
                return {'status': response.status}
            if i == 0:
                data = json.load(response)
                result = {k: data[k] for k in ('boot_id', 'uptime_ms', 'free_heap',
                          'largest_free_block', 'minimum_free_heap', 'revision')}
            else:
                # Drain the stream; do not retain names, mappings or other profile data.
                while response.read(4096):
                    pass
                result = {}
            return dict(result, status=200, ms=round((time.monotonic()-start)*1000))
        except (OSError, http.client.HTTPException, ValueError, KeyError) as error:
            conn.close()
            return {'status': type(error).__name__}

    first_boot = None
    lowest = None
    failures = 0
    restart = False
    try:
        with ThreadPoolExecutor(max_workers=args.clients) as pool:
            for n in range(args.samples):
                rows = list(pool.map(sample, range(args.clients)))
                print(json.dumps(dict(sample=n+1, requests=rows)), flush=True)
                failures += sum(r['status'] != 200 for r in rows)
                status = rows[0]
                if 'boot_id' in status:
                    if first_boot is None:
                        first_boot = status['boot_id']
                    restart |= first_boot != status['boot_id']
                    block = status['largest_free_block']
                    lowest = block if lowest is None else min(lowest, block)
                if n+1 < args.samples:
                    time.sleep(args.interval)
    finally:
        for conn in sockets:
            conn.close()
    print(json.dumps(dict(requests=args.samples*args.clients, failures=failures,
                          reboot_observed=restart, smallest_sampled_block=lowest)))
    return int(bool(failures or restart))

if __name__ == '__main__':
    raise SystemExit(run())
