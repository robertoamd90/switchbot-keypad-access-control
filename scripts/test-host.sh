#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
crypto_source="$(python3 "$root/scripts/prepare-host-crypto.py")"
json_source="$(python3 "$root/scripts/prepare-host-json.py")"
cmake -S "$root/tests/host" -B "$root/build/host" -DSKAC_SANITIZERS=ON -DSKAC_CRYPTO_SOURCE="$crypto_source" -DSKAC_JSON_SOURCE="$json_source"
cmake --build "$root/build/host" --parallel
ctest --test-dir "$root/build/host" --output-on-failure
