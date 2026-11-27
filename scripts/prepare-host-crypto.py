#!/usr/bin/env python3
"""Locate or fetch the pinned external SDK crypto source; never vendor it."""
import fcntl
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
pin = json.loads((root / "config/crypto-source.json").read_text())

def git(path, *args):
    return subprocess.check_output(["git", "-C", str(path), *args], text=True).strip()

def verify(source):
    if git(source, "rev-parse", "HEAD") != pin["commit"]:
        sys.exit("Host crypto source differs from reviewed SDK submodule commit")
    if Path(git(source, "rev-parse", "--show-toplevel")).resolve() != source.resolve():
        sys.exit("Host crypto path is not the pinned source repository root")
    if git(source, "status", "--porcelain", "--untracked-files=no"):
        sys.exit("Host crypto source has tracked changes")
    crypto = source / pin["source_subdir"]
    if not (crypto / "CMakeLists.txt").is_file():
        sys.exit("Pinned crypto source is incomplete")
    print(f"Verified host crypto source {pin['commit']}", file=sys.stderr)
    print(crypto.resolve())

candidate = os.environ.get("SKAC_MBEDTLS_SOURCE")
if candidate:
    verify(Path(candidate))
    sys.exit(0)
if os.environ.get("IDF_PATH"):
    candidate = Path(os.environ["IDF_PATH"]) / "components/mbedtls/mbedtls"
    verify(candidate)
    sys.exit(0)
cache = Path(tempfile.gettempdir()) / f"skac-deps-{os.getuid()}"
cache.mkdir(mode=0o700, parents=True, exist_ok=True)
if cache.is_symlink() or cache.stat().st_uid != os.getuid():
    sys.exit("Unsafe dependency cache ownership/path")
source = cache / ("mbedtls-" + pin["commit"])
with (cache / "fetch.lock").open("w") as lock:
    fcntl.flock(lock, fcntl.LOCK_EX)
    if not source.exists():
        with tempfile.TemporaryDirectory(prefix="crypto-fetch-", dir=cache) as temporary:
            staging = Path(temporary) / "source"
            def command(*args):
                subprocess.run(args, check=True, stdout=sys.stderr)
            command("git", "init", "--quiet", str(staging))
            command("git", "-C", str(staging), "remote", "add", "origin", pin["repository"])
            command("git", "-C", str(staging), "fetch", "--quiet", "--depth=1", "origin", pin["commit"])
            command("git", "-C", str(staging), "checkout", "--quiet", "--detach", "FETCH_HEAD")
            if git(staging, "rev-parse", "HEAD") != pin["commit"]:
                sys.exit("Fetched unexpected dependency commit")
            staging.rename(source)
    verify(source)
