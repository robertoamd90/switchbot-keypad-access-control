#!/usr/bin/env python3
"""Verify/fetch the exact registry cJSON core used natively; no vendoring."""
import fcntl
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import urllib.request
import zipfile
pin = json.loads((Path(__file__).resolve().parents[1] / "config/json-source.json").read_text())
override = os.environ.get("SKAC_CJSON_SOURCE")
root = Path(override) if override else Path(tempfile.gettempdir()) / ("skac-json-" + str(os.getuid()))
def valid():
    return all((root / n).is_file() and hashlib.sha256((root / n).read_bytes()).hexdigest() == h
               for n, h in pin["files"].items())
if override:
    if not valid():
        sys.exit("cJSON source hash mismatch")
else:
    root.mkdir(parents=True, exist_ok=True)
    with (root / ".skac.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if not valid():
            data = urllib.request.urlopen(pin["archive_url"], timeout=30).read(4 * 1024 * 1024)
            with zipfile.ZipFile(io.BytesIO(data)) as archive:
                for name, expected in pin["files"].items():
                    matches = [n for n in archive.namelist() if n == name or n.endswith("/" + name)]
                    content = next((b for n in matches for b in [archive.read(n)]
                                    if hashlib.sha256(b).hexdigest() == expected), None)
                    if content is None:
                        sys.exit("Registry cJSON hash mismatch: " + name)
                    p = root / name
                    p.parent.mkdir(parents=True, exist_ok=True)
                    p.write_bytes(content)
print(root.resolve())
