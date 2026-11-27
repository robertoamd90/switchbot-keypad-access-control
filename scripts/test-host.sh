#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cmake -S "$root/tests/host" -B "$root/build/host" -DSKAC_SANITIZERS=ON
cmake --build "$root/build/host" --parallel
ctest --test-dir "$root/build/host" --output-on-failure
