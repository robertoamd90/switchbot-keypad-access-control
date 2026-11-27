#!/usr/bin/env python3
"""Build an isolated source snapshot; ESP-IDF rejects source paths with spaces."""
import fcntl
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
pin = json.loads((root / "config/toolchain.json").read_text())
if len(sys.argv) < 2 or sys.argv[1] not in pin["targets"]:
    sys.exit("Usage: scripts/build.sh esp32|esp32c3 [idf.py arguments]")
subprocess.run([sys.executable, str(root / "scripts/check-idf.py")], check=True)
target = sys.argv[1]
identity = hashlib.sha256(str(root).encode()).hexdigest()[:16]
base = Path(os.environ.get("SKAC_BUILD_ROOT", str(Path(tempfile.gettempdir()) / "skac-builds")))
profile = pin["profile"]
if not isinstance(profile, str) or not re.fullmatch(r"[a-z0-9_-]+", profile):
    sys.exit("Invalid build profile")
work = base.resolve() / identity / profile / target
if any(ch.isspace() for ch in str(work)):
    sys.exit("SKAC_BUILD_ROOT must not contain whitespace (ESP-IDF constraint)")
work.mkdir(parents=True, exist_ok=True)
# Serializes the same target; different targets have isolated snapshots/outputs.
with (work / "build.lock").open("w") as lock:
    fcntl.flock(lock, fcntl.LOCK_EX)
    source = work / "source"
    if source.exists():
        shutil.rmtree(source)
    source.mkdir()
    for name in ["CMakeLists.txt", "main", "components", "configs", "partitions", "config"]:
        src = root / name
        if src.is_dir():
            shutil.copytree(src, source / name, ignore=shutil.ignore_patterns("__pycache__"))
        else:
            shutil.copy2(src, source / name)
    dependency_lock = root / "config" / "locks" / (target + ".lock")
    if dependency_lock.exists():
        shutil.copy2(dependency_lock, source / "dependencies.lock")
    build = work / "build"
    print(f"Isolated {target} source: {source}\nBuild/artifacts: {build}", flush=True)
    sdk = Path(os.environ["IDF_PATH"])
    command = [sys.executable, str(sdk / "tools/idf.py"), "-B", str(build),
               "-D", f"IDF_TARGET={target}", "-D", f"SDKCONFIG={build / 'sdkconfig'}",
               "-D", f"SDKCONFIG_DEFAULTS={source / 'configs/sdkconfig.defaults'}"]
    command += sys.argv[2:] or ["build"]
    subprocess.run(command, cwd=source, check=True)
