#!/usr/bin/env bash
# Local equivalent of .github/workflows/validate.yml (AGENTS.md "CI policy"); optional quick check.
# Usage: scripts/local-ci.sh [core|full]   (default core; full adds S3/C6/C5 qualification)
# Candidates are built from the committed HEAD and need a clean worktree: commit first.
# Requires an ESP-IDF v6.0.3 environment (IDF_PATH), node and Chrome.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
scope="${1:-core}"
case "$scope" in core) targets="esp32 esp32c3" ;; full) targets="esp32 esp32c3 esp32s3 esp32c6 esp32c5" ;;
  *) echo "usage: $0 [core|full]" >&2; exit 2 ;; esac
: "${IDF_PATH:?source the ESP-IDF v6.0.3 export.sh first}"
cd "$root"
[ -z "$(git status --porcelain)" ] ||
  { echo "Commit first: candidate builds require a clean worktree and build the committed HEAD." >&2; exit 1; }
step() { printf '\n== %s\n' "$*"; }

step "host tests (ASan/UBSan)";        scripts/test-host.sh
step "packaging regression tests";     python3 -m unittest discover -s tests/packaging
step "embedded UI lifecycle (Chrome)"; node tests/browser/lifecycle.mjs
inputs="$root/build/local-ci/$(git rev-parse --short HEAD)"
rm -rf "$inputs"
for target in $targets; do
  step "firmware candidate $target"
  SKAC_CANDIDATE_DIR="$inputs/$target" scripts/build.sh "$target" --candidate
done
step "private installer (ESP32/C3)"
rm -rf build/candidate-inputs/esp32 build/candidate-inputs/esp32c3 && mkdir -p build/candidate-inputs
cp -R "$inputs/esp32/esp32" build/candidate-inputs/esp32
cp -R "$inputs/esp32c3/esp32c3" build/candidate-inputs/esp32c3
python3 scripts/package-installer.py
python3 scripts/package-installer.py --verify build/installer
node tests/browser/test_installer.mjs build/installer --offline
if [ "$scope" = full ]; then
  step "qualification installer (five targets)"
  for target in esp32s3 esp32c6 esp32c5; do
    python3 scripts/package-installer.py --verify-build "$target" "$inputs/$target/$target"
  done
  rm -rf build/qualification-inputs && mkdir -p build/qualification-inputs
  for target in $targets; do cp -R "$inputs/$target/$target" "build/qualification-inputs/$target"; done
  python3 scripts/package-installer.py --qualification
  python3 scripts/package-installer.py --qualification --verify build/installer-qualification
  node tests/browser/test_installer.mjs build/installer-qualification --qualification --offline
  step "installer site from the ten release images (as Pages builds it)"
  rm -rf build/release-images && mkdir -p build/release-images
  cp build/installer-qualification/firmware/*.bin build/installer-qualification/ota/*.bin build/release-images/
  python3 scripts/package-installer.py --site build/release-images build/pages-site
  node tests/browser/test_installer.mjs build/pages-site --qualification --offline
fi
step "PASS local CI ($scope) at $(git rev-parse --short HEAD)"
