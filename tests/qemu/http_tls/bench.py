#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Build and run the ESP32-C3 QEMU HTTP/HTTPS transport bench.

Usage: bench.py [--stack BYTES] [--build-only]
Environment: IDF_PATH (exported ESP-IDF v6.0.3), SKAC_QEMU_BENCH (work directory
without whitespace, default /tmp/skac-http-qemu), SKAC_QEMU (qemu-system-riscv32).
Only loopback endpoints with a synthetic CA are contacted.
"""
import argparse, http.server, json, os, shutil, ssl, subprocess, sys, threading, time
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--stack", type=int, default=6144)
parser.add_argument("--build-only", action="store_true")
parser.add_argument("--plaintext-max", action="store_true",
                    help="send maximum configured URL, headers and body to the synthetic plaintext endpoint")
args = parser.parse_args()
base = Path(os.environ.get("SKAC_QEMU_BENCH", "/tmp/skac-http-qemu"))
if any(c.isspace() for c in str(base)):
    sys.exit("SKAC_QEMU_BENCH must not contain whitespace (ESP-IDF constraint)")
app, build = base / "app", base / "build"

# Stage the bench with the unmodified production transport, as in the original run.
if app.exists():
    shutil.rmtree(app)
shutil.copytree(here, app, ignore=shutil.ignore_patterns("bench.py", "README.md", "__pycache__"))
include = app / "main/include"
include.mkdir()
shutil.copy2(root / "components/access_manager/access_http_send.c", app / "main")
shutil.copy2(root / "components/access_manager/include/access_http_send.h", include)
size = next(l.split()[2] for l in (root / "components/access_manager/include/access_settings.h").read_text().splitlines()
            if l.startswith("#define ACCESS_HTTP_DATA_SIZE "))
(include / "access_settings.h").write_text(f"#pragma once\n#define ACCESS_HTTP_DATA_SIZE {size}\n")
(include / "bench_config.h").write_text(
    f"#pragma once\n#define BENCH_EPOCH {int(time.time())}\n#define BENCH_STACK_BYTES {args.stack}\n"
    f"#define BENCH_PLAINTEXT_MAX {1 if args.plaintext_max else 0}\n")
shutil.copytree(root / "partitions", app / "partitions")

# Synthetic RSA-2048 CA and a leaf for 10.0.2.100; 10.0.2.101 exercises a name mismatch.
def openssl(*command):
    subprocess.run(["openssl", *command], cwd=base, check=True, capture_output=True)
if not (base / "test-leaf.pem").exists():
    (base / "test-leaf.ext").write_text("subjectAltName=IP:10.0.2.100\nbasicConstraints=critical,CA:FALSE\n"
                                        "keyUsage=digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\n")
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=SKAC Synthetic Bench CA",
            "-keyout", "test-ca.key", "-out", "test-ca.pem")
    openssl("req", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.100", "-keyout", "test-leaf.key", "-out", "test-leaf.csr")
    openssl("x509", "-req", "-in", "test-leaf.csr", "-CA", "test-ca.pem", "-CAkey", "test-ca.key", "-CAcreateserial",
            "-days", "1", "-extfile", "test-leaf.ext", "-out", "test-leaf.pem")
(base / "bundle.defaults").write_text(f'CONFIG_MBEDTLS_CUSTOM_CERTIFICATE_BUNDLE_PATH="{base / "test-ca.pem"}"\n')

defaults = ";".join(str(p) for p in (root / "configs/sdkconfig.defaults", app / "sdkconfig.defaults", base / "bundle.defaults"))
subprocess.run([sys.executable, str(Path(os.environ["IDF_PATH"]) / "tools/idf.py"), "-C", str(app), "-B", str(build),
                "-D", "IDF_TARGET=esp32c3", "-D", f"SDKCONFIG={build / 'sdkconfig'}", "-D", f"SDKCONFIG_DEFAULTS={defaults}",
                "build"], check=True)
if args.build_only:
    sys.exit(0)

flash = bytearray(b"\xff" * (4 * 1024 * 1024))
for offset, name in json.loads((build / "flasher_args.json").read_text())["flash_files"].items():
    data = (build / name).read_bytes(); start = int(offset, 16); flash[start:start + len(data)] = data
(base / "bench.bin").write_bytes(flash)
efuse = bytearray(1024); efuse[0x26] = 0x0C  # Same eFuse image as the recorded run.
(base / "efuse.bin").write_bytes(efuse)

class Endpoint(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        self.check_request_body(self.rfile.read(int(self.headers.get("Content-Length", "0"))))
        self.send_response(204); self.send_header("Content-Length", "0"); self.end_headers()
    def do_DELETE(self):
        self.check_request_body(self.rfile.read(int(self.headers.get("Content-Length", "0"))))
        self.send_response(204); self.send_header("Content-Length", "0"); self.end_headers()
    def check_request_body(self, body):
        if args.plaintext_max:
            if self.command == "POST":
                assert self.path == "/" + "p" * (1024 - len("http://10.0.2.100:8081/"))
                assert self.headers["X-Test"] == "h" * (1024 - len("X-Test: "))
                assert body == b"x" * 2048
            else:
                assert self.command == "DELETE" and self.path == "/" + "p" * (1024 - len("http://10.0.2.100:8081/"))
                assert "X-Test" not in self.headers and not body
        else:
            assert body == b"synthetic"
    def log_message(self, *args): pass
servers = []
for secure in ((False, False) if args.plaintext_max else (False, True, True)):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Endpoint)
    if secure:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(base / "test-leaf.pem", base / "test-leaf.key")
        server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start(); servers.append(server)
guest_addresses = ["10.0.2.100", "10.0.2.100"] if args.plaintext_max else ["10.0.2.100", "10.0.2.100", "10.0.2.101"]
guest_ports = [8081, 8082] if args.plaintext_max else [8081, 8443, 8444]
forwards = "".join(f",guestfwd=tcp:{a}:{g}-tcp:127.0.0.1:{s.server_port}"
                   for a, g, s in zip(guest_addresses, guest_ports, servers))
serial = base / "serial.log"
serial.write_bytes(b"")
qemu = os.environ.get("SKAC_QEMU", "qemu-system-riscv32")
process = subprocess.Popen([qemu, "-machine", "esp32c3", "-nographic", "-monitor", "none",
    "-drive", f"file={base / 'efuse.bin'},if=none,format=raw,id=efuse",
    "-global", "driver=nvram.esp32c3.efuse,property=drive,value=efuse",
    "-global", "driver=timer.esp32c3.timg,property=wdt_disable,value=true",
    "-serial", f"file:{serial}", "-drive", f"file={base / 'bench.bin'},if=mtd,format=raw",
    "-nic", "user,model=open_eth,restrict=on" + forwards], stdin=subprocess.DEVNULL)
deadline = time.monotonic() + 80
try:
    while process.poll() is None and time.monotonic() < deadline:
        time.sleep(0.2)
        if any(m in serial.read_bytes() for m in (b"BENCH_DONE", b"BENCH_NO_IP", b"Guru Meditation", b"stack overflow", b"abort()")):
            break
finally:
    if process.poll() is None:
        process.terminate()
    try: process.wait(2)
    except subprocess.TimeoutExpired: process.kill()
print("\n".join(l for l in serial.read_text(errors="replace").splitlines() if l.startswith(("MEASURE", "BENCH_")) or "overflow" in l))
