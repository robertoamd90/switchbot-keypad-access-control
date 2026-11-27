# Development foundation

Current scope/next task: V1_RECOVERY_PLAN.md and ADR-019. Current capabilities and historical evidence are in IMPLEMENTATION_STATUS.md. Advanced auth/owner/worker below describes existing research code, not a mandatory V1 startup design. This firmware does not implement keypad interoperability or access control. Do not flash it onto a production system. No hardware was flashed during development validation.

## SDK and isolated builds

Use the official recursive ESP-IDF v6.0.3 checkout at `76f5dedd9950a3012fee8fb7d5586df21fc67802`. Install its ESP32/ESP32-C3 tools and Python environment using the SDK's documented installation process, then activate it:

```sh
. /path/to/esp-idf-v6.0.3/export.sh
scripts/build.sh esp32
scripts/build.sh esp32c3
```

config/toolchain.json pins the SDK source, target set, profile and official CI image digest. scripts/check-idf.py rejects a wrong source SHA or tracked SDK modifications. scripts/build.sh takes an isolated snapshot of the required sources under the system temporary directory, one directory/lock per repository/profile/target. This handles ESP-IDF's prohibition on whitespace in source paths, including this project's current workspace path. Build/artifact paths are printed. Override SKAC_BUILD_ROOT with an absolute whitespace-free directory if needed. No generated binary/sdkconfig is committed. Build commands default to compilation, not flashing.

The current `4m-dev-v2` layout separates nonsecret config, protected owner NVS and its key partition, with dual OTA slots of 0x1d0000 bytes. It is incompatible with v1; no OTA migration is supported (see PROTECTED_STORAGE.md). Build caches are isolated by profile and SoC. It enables no security-fuse or key provisioning. It is an explicit **development** profile, not a final production minimum/security/history design. Rollback is configured, but no update workflow/rollback hardware validation is implemented yet. There are no compiled board pin profiles or initial GPIO assignments. The runtime configuration is not applied to physical outputs in this increment.

## Host validation

```sh
scripts/test-host.sh
```

Requires CMake, Git, Python 3 and a C11 Clang/GCC toolchain. The script verifies IDF_PATH/SKAC_MBEDTLS_SOURCE or fetches the exact SDK crypto submodule into an external temporary cache; first use therefore needs network access unless a verified source is supplied. The tests use strict warnings, ASan and UBSan; CTest reports configuration, storage, hardware, policy, executor, console, real-crypto, internal authentication and protected-owner suites. Authentication includes real 600000-iteration derivations, so sanitizer runs take longer than pure state tests. Neither links IDF nor uses hardware. Assertions remain enabled even in optimized builds. Storage tests use an explicit atomic-per-key fake backend with injected failures; they do not establish physical NVS behavior.

## Nonsecret configuration format v1

Independent explicit little-endian encoding, maximum 352 bytes: 20-byte header (`SKCF`, uint16 schema, target byte, zero flags, uint64 generation, uint16 total length, zero reserved bytes), 8-byte hardware prefix (optional LED pin/polarity, optional button pin/polarity, count and three zero reserved bytes), zero to eight 40-byte named output entries, then CRC32/IEEE. Each output has pin, boolean polarity, mode, zero reserved byte, uint32 pulse milliseconds and a zero-padded 32-byte name. Unassigned optional pins encode as 255; other pins must be <64 structurally. Target/module electrical validation is a separate required layer. Names are initially 1–31 printable ASCII bytes; Unicode label support is a later schema/UI decision. Pulses are 1–60000 ms; state mode has no pulse duration. No arbitrary start-active field exists.

Decoder rejects malformed lengths, checksum, target/schema, reserved fields, booleans, duplicate pins/names and invalid mode/duration. It leaves its output unchanged on failure. CRC detects damage, not forgery. This format contains **no secrets**; it must not be extended with pairing/admin/network secrets without a reviewed protected-store design and schema migration. Unknown schema versions are rejected; migration is not yet implemented.

Store namespace `skac` in partition `config` contains `bank0`, `bank1` and `active`. The commit marker identifies the sole authoritative bank/generation. Save validates/stages/commits/readbacks before marker replacement. Load never revives an old bank when committed data is damaged. Generation compare-and-save detects stale edits; the store API has one configuration owner and must never run on the access/BLE path. A write error can occur after durable commit, so reload before retry/application. NVS startup error never triggers erase. Factory recovery and live application remain future work. Hardware capability validation and initial protected-owner persistence now exist separately; see HARDWARE.md and PROTECTED_STORAGE.md.

## CI and provenance

Private validation runs host sanitizer tests and ESP32/C3 builds. Checkout is pinned by commit, SDK image by digest, permissions are read-only, credential persistence disabled, and no release/deployment/upload job exists. External SDK components remain upstream-licensed build dependencies; review actual linked licenses/notices before distributing binaries. All current SKAC implementation/tests are independently authored; no unlicensed reference code or fixtures have been imported.

Crypto wrapper/startup evidence and host/native differences are documented in CRYPTO_BACKEND.md. The lightweight startup check does not generate owner credentials or expose a listener. Preserve its sole-owner entropy/peripheral ordering when adding radios.

The native auth worker is created statically at boot but starts blocked without jobs or a live account/service. Host worker tests use the actual adapter with a pthread shim and actual public-fixture derivations, adding runtime to the sanitizer suite. AUTH_WORKER.md distinguishes this from native scheduling and hardware validation.
