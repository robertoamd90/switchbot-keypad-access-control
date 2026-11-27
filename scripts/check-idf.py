#!/usr/bin/env python3
"""Reject an SDK that differs from the reviewed source commit (no network)."""
import json
import os
from pathlib import Path
import subprocess
import sys

pin = json.loads((Path(__file__).resolve().parents[1] / "config/toolchain.json").read_text())
sdk = os.environ.get("IDF_PATH")
if not sdk:
    sys.exit("Source the pinned ESP-IDF export.sh first")
actual = subprocess.check_output(["git", "-C", sdk, "rev-parse", "HEAD"], text=True).strip()
if actual != pin["commit"]:
    sys.exit(f"SDK mismatch: expected {pin['commit']}, found {actual}")
if subprocess.check_output(["git", "-C", sdk, "status", "--porcelain", "--untracked-files=no"], text=True):
    sys.exit("SDK has tracked modifications; use a clean checkout")
print(f"Verified ESP-IDF {pin['version']} at {actual}")
