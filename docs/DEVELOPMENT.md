# Development, builds and local packaging

Use the [beta roadmap](ROADMAP.md) for priorities and [implementation status](IMPLEMENTATION_STATUS.md) for current firmware and bench evidence. Use authorized isolated devices for any physical validation.

## SDK and isolated builds

Use the official recursive ESP-IDF v6.0.3 checkout at `76f5dedd9950a3012fee8fb7d5586df21fc67802`. Install its ESP32/ESP32-C3 tools and Python environment using the SDK's documented installation process, then activate it:

```sh
. /path/to/esp-idf-v6.0.3/export.sh
scripts/build.sh esp32
scripts/build.sh esp32c3
```

config/toolchain.json pins the SDK source, target set, profile and official CI image digest. scripts/check-idf.py rejects a wrong source SHA or tracked SDK modifications. scripts/build.sh takes an isolated snapshot of the required sources under the system temporary directory, one directory/lock per repository/profile/target. This handles ESP-IDF's prohibition on whitespace in source paths, including this project's current workspace path. Build/artifact paths are printed. Override SKAC_BUILD_ROOT with an absolute whitespace-free directory if needed. No generated binary/sdkconfig is committed. Build commands default to compilation, not flashing.

The current `4m-dev-v2` layout has two 1,900,544 B application slots and separate configuration and secret partitions. Normal builds enable no key or eFuse provisioning. Use application-only OTA for a compatible configured controller. Upgrading from a different partition layout has no supported OTA migration. See [Hardware](HARDWARE.md) and [Quickstart](BETA_QUICKSTART.md).

## Local installer package

Build both targets from the same commit using the commands above. Keep `SKAC_BUILD_ROOT` the same for build and packaging if you override it. Use normal images with `SKAC_DEVICE_HTTP_TEST` and `SKAC_DEVICE_BLE_TEST` off.

```sh
python3 scripts/package-installer.py
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/installer
```

Open `http://localhost:8080`. The ignored output holds a chip-family manifest, four full-install parts per target and SHA-256 checksums. The Web Serial page uses the pinned CDN component. For an existing compatible controller, the target-specific application image is `skac.bin` from its build directory. Match the target and layout before OTA. The private validation workflow currently runs tests and compiles both targets. A distributable package must still identify a common source revision and carry its validated artifacts and notices. [Packaging acceptance](ROADMAP.md#1-produce-a-repeatable-private-candidate-package)

## Host validation

```sh
scripts/test-host.sh
```

Requires CMake, Git, Python 3 and a C11 Clang/GCC toolchain. The script verifies IDF_PATH/SKAC_MBEDTLS_SOURCE or fetches the exact SDK crypto submodule into an external temporary cache; first use therefore needs network access unless a verified source is supplied. The tests use strict warnings, ASan and UBSan; CTest reports configuration, storage, hardware, policy, executor, console, real-crypto, internal authentication and protected-owner suites. Authentication includes real 600000-iteration derivations, so sanitizer runs take longer than pure state tests. Neither links IDF nor uses hardware. Assertions remain enabled even in optimized builds. Storage tests use an explicit atomic-per-key fake backend with injected failures; they do not establish physical NVS behavior.

## CI and provenance

Private validation runs host sanitizer tests and ESP32/C3 builds. Checkout is pinned by commit, the SDK image by digest and permissions are read-only. The workflow performs no deployment or release. Host tests use verified pinned cJSON and crypto sources. Native dependency locks live in `config/locks`. For browser tests with synthetic APIs see [the browser test instructions](../tests/browser/README.md).

The firmware and installer license inventory is tracked in [PROVENANCE.md](PROVENANCE.md) and [third-party notices](../THIRD_PARTY_NOTICES.md). The optional owner storage and advanced auth worker are historical research outside V1 startup. For the older foundation layout and its implementation record, see `7827276:docs/DEVELOPMENT.md` in Git and the [historical checkpoint records](IMPLEMENTATION_STATUS.md#historical-checkpoint-records). Current configuration, storage and migration are described in [API contracts](API_CONTRACTS.md#configuration-history-and-recovery).

Development-only HTTP and BLE fixtures run only on explicitly authorized lab images and devices. Keep both options off in a normal package. Use a separate build root for fixture images. Preserve saved configuration on configured devices.
