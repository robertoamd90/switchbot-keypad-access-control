# SPDX-License-Identifier: GPL-3.0-only
import http.server
import subprocess
import sys
import threading

requests = []
class Endpoint(http.server.BaseHTTPRequestHandler):
    def handle_action(self):
        requests.append((self.command, self.path, self.headers['Authorization'],
                         self.headers['Content-Type'], self.rfile.read(int(self.headers['Content-Length']))))
        if self.path == '/timeout':
            self.rfile.read(1)  # released by client close after read timeout
            return
        self.send_response(307 if self.path == '/redirect' else 201)
        self.send_header('Location', '/unexpected')
        self.end_headers()

    do_GET = do_POST = do_PUT = do_PATCH = do_DELETE = handle_action

def run(url, method, status, *options):
    subprocess.run([sys.argv[1], url, method, str(status), *options], check=True, timeout=5)

with http.server.ThreadingHTTPServer(('127.0.0.1', 0), Endpoint) as server:
    base = f'http://127.0.0.1:{server.server_port}'
    thread = threading.Thread(target=server.serve_forever)
    thread.start()
    try:
        cases = [(verb, '/ok?q=1', 201) for verb in ('GET','POST','PUT','PATCH','DELETE')]
        cases += [('GET','/redirect',307), ('POST','/timeout',-1)]
        for verb, path, status in cases:
            run(base+path, verb, status)
        long_path = "/long?q=" + "x" * (1024 - len(base) - len("/long?q="))
        run(base + long_path, "DELETE", 201, "no-headers")
        subprocess.run([sys.argv[1], '--saved-bearer', base + '/saved-bearer',
                        'POST', '201', 'integration-token'], check=True, timeout=5)
        assert requests == [(verb,path,'Bearer synthetic','application/json',b'{"event":42}')
                            for verb,path,_ in cases] + [("DELETE",long_path,None,None,b'{"event":42}'),
                             ('POST','/saved-bearer','Bearer integration-token',
                              'application/json',b'{"event":42}')]
    finally:
        server.shutdown()
        thread.join()
run(base+'/disconnected','GET',-1)
run(base.replace('http:', 'https:')+'/tls','POST',-1)
