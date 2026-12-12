# Development, builds and releases

Priorities: [roadmap](ROADMAP.md). Current state: [implementation status](IMPLEMENTATION_STATUS.md). Rules, including the CI policy: [AGENTS.md](../AGENTS.md). Physical validation uses authorized isolated devices only.

## Everyday commands

Activate the SDK first: `. ~/esp/esp-idf-v6.0.3/export.sh` (or your checkout of the pinned SDK, see below).

| Command | What it does |
| --- | --- |
| `scripts/local-ci.sh core` | Local equivalent of the CI core scope: host tests, ESP32/C3 candidates, installer and browser checks. Needs a clean, committed worktree |
| `scripts/local-ci.sh full` | Adds the S3/C6/C5 builds, the five-target installer and the release-sourced site check |
| `scripts/test-host.sh` | Host unit tests only (ASan/UBSan) |
| `scripts/build.sh <target>` | Development build for one chip |
| `gh workflow run validate.yml --ref <branch> -f scope=core\|full` | Manual GitHub validation of a branch without a pull request; never for documentation-only changes |
| `python3 scripts/release.py <tag> [--publish]` | Verifies and publishes a release from the CI artifacts of `main` (see below) |
| `python3 scripts/ota-update.py <ip> <build-dir>` | Application-only OTA of a bench board; reads `running_offset` first and keeps settings |
| `python3 scripts/soak.py <ip> <hours>` | Long-duration soak with one synthetic HTTPS action, sampled every minute |
| `python3 scripts/s0-scenario.py`, `ab-heap.py`, `measure-stability.py` | Resource acceptance scenario, A/B heap comparison and read-only stability sampling (see each script's header) |

## SDK and isolated builds

Use the official recursive ESP-IDF v6.0.3 checkout at `76f5dedd9950a3012fee8fb7d5586df21fc67802`. Install its tools for the [configured targets](../config/toolchain.json) and the Python environment using the SDK's documented installation process, then activate it:

```sh
. /path/to/esp-idf-v6.0.3/export.sh
scripts/build.sh esp32
scripts/build.sh esp32c3
scripts/build.sh esp32s3
scripts/build.sh esp32c6
scripts/build.sh esp32c5
```

config/toolchain.json pins the SDK source, target set, profile and official CI image digest. scripts/check-idf.py rejects a wrong source SHA or tracked SDK modifications. scripts/build.sh takes an isolated snapshot of the required sources under the system temporary directory, one directory/lock per repository/profile/target. This handles ESP-IDF's prohibition on whitespace in source paths, including this project's current workspace path. Build/artifact paths are printed. Override SKAC_BUILD_ROOT with an absolute whitespace-free directory if needed. No generated binary/sdkconfig is committed. Build commands default to compilation, not flashing.

The current `4m-dev-v2` layout has two 1,900,544 B application slots and separate configuration and secret partitions. Normal builds enable no key or eFuse provisioning. Use application-only OTA for a compatible configured controller. Upgrading from a different partition layout has no supported OTA migration. See [Hardware](HARDWARE.md) and [Quickstart](BETA_QUICKSTART.md).

## Candidate build and local installer

Activate the pinned SDK as above, then run these commands from a clean Git checkout. Candidate builds compile a fresh snapshot of the commit with the pinned dependency lock for each chip and turn off the development fixtures. The plain development build does not produce candidate inputs.

```sh
scripts/build.sh esp32 --candidate
scripts/build.sh esp32c3 --candidate
python3 scripts/package-installer.py
python3 scripts/package-installer.py --verify build/installer
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/installer
```

Candidate inputs go to `build/candidate-inputs/<target>/`. Set `SKAC_CANDIDATE_DIR` consistently for both builds and packaging to use a different input directory. A successful package replaces the entire ignored `build/installer/` tree.

| Entry | Purpose |
|---|---|
| `index.html`, `app.js`, `styles.css`, `manifest.json` | Web Serial installer and chip-specific flash map |
| `firmware/skac-<target>-<version>-<short-commit>-full.bin` | Full image written from `0x0`: bootloader, partition table, initial OTA data and application at their offsets, erased flash elsewhere (settings and Wi-Fi are erased) |
| `ota/skac-<target>-<version>-<short-commit>-ota.bin` | Application-only image for a compatible configured controller |
| `build-metadata.json`, `sha256.json` | Full source commit, SDK and dependency pins, per-target ELF digests and SHA-256 for each delivered file |
| `RELEASE_NOTES.md` and license documents | Candidate scope, acceptance limits and notices |

Open `http://localhost:8080` in a desktop browser with Web Serial. The installer uses a pinned CDN component. Use the matching application-only image for OTA and confirm the target and layout before uploading.

The validation run keeps `installer-candidate-<commit>` under **Artifacts** for seven days. Extract it and, from the matching Git revision, run `python3 scripts/package-installer.py --verify <extracted-directory>`. The verifier checks the file inventory, hashes, chip/flash headers, partition layout, offsets and OTA identity. Compare the full source commit in the metadata with the CI run and the expected ELF digest with the running firmware identity during hardware acceptance.

Run `python3 -m unittest discover -s tests/packaging` for the package regression suite. With Node.js 22+ and Chrome available, `node tests/browser/test_installer.mjs build/installer --offline` checks asset URLs and fallback behavior with the CDN blocked. Omit `--offline` to check the pinned component with network access. Set `CHROME_BIN` if Chrome is installed at a custom path. Browser tests leave physical USB installation for [hardware acceptance](ROADMAP.md#3-accept-that-same-candidate-on-isolated-hardware).

## Five-target qualification installer

The `package-qualification` CI job downloads the five sealed build inputs from the same run and assembles `installer-qualification-<commit>` without rebuilding firmware. This artifact contains ESP32, ESP32-C3, ESP32-S3, ESP32-C6 and ESP32-C5. The installer, OTA links and release notes mark S3, C6 and C5 as build-qualified with physical acceptance pending. The separate beta job still produces the two-target candidate.

To repackage locally, extract the sealed inputs under `build/qualification-inputs/<target>/` for the matching clean checkout. Set `SKAC_CANDIDATE_DIR` to use another input directory. The output is `build/installer-qualification/`.

```sh
python3 scripts/package-installer.py --qualification
python3 scripts/package-installer.py --qualification --verify build/installer-qualification
node tests/browser/test_installer.mjs build/installer-qualification --qualification --offline
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/installer-qualification
```

ESP Web Tools 10.5.2 compares the detected `CHIP_NAME` with the manifest's `chipFamily` and uses the matching build without a `serialType` restriction. Its pinned esptool-js 0.7.0 recognizes all five manifest identifiers. The published component keeps image flash settings during installation. The sealed builds match its bootloader offsets of `0x1000` for ESP32, `0x0` for C3/S3/C6 and `0x2000` for C5. The packager merges the parts into the full image and validates each of them inside it: bootloader at its offset, partition table at `0x8000`, initial OTA data at `0x30000`, application in `ota_0` at `0x40000`, erased flash everywhere else. Browser tests verify manifest and download behavior. USB detection and flashing on the qualification targets remain pending physical acceptance. [Pinned ESP Web Tools release](https://github.com/esphome/esp-web-tools/releases/tag/10.5.2) · [Pinned loader dependency](https://github.com/esphome/esp-web-tools/blob/5925f9e20ed1d9a2c3f40760b5cb7879854d1736/package-lock.json) · [esptool-js target source](https://github.com/espressif/esptool-js/tree/v0.7.0/src/targets)

## Release and web installer

A release carries ten files: `skac-<chip>-<version>-<short-commit>-full.bin` and `…-ota.bin` for each of the five chips. They are the CI images of the tagged `main` commit, never a local build. Releases, Pages and board updates need maintainer authorization.

1. **Release branch.** Set `PROJECT_VER` in `CMakeLists.txt` to the new version (`<x.y.z[-pre]>+4m-dev-v2`). Write `docs/releases/<tag>.md` in the format of the previous notes. Update the latest release in `docs/IMPLEMENTATION_STATUS.md` and the status line of `docs/ROADMAP.md`.
2. **Pull request.** Open it against `main`; CI runs on every push. Merge with a merge commit only when it is green. The merge commit is the release commit.
3. **CI on `main`.** The push run builds the sealed images and uploads `installer-qualification-<commit>`. Artifacts last seven days, so publish within that window or push a new commit.
4. **Dry run.** On a clean checkout of `origin/main`: `python3 scripts/release.py <tag>`. It checks the version against the tag, the release notes, the successful CI run and the ten image names. It re-verifies the bundle and the installer site against the checkout. The images, the release body and the OTA inputs end up in `build/release/<tag>/`.
5. **Publish.** `python3 scripts/release.py <tag> --publish`. It creates the annotated tag on the commit, then the release with the ten images; tags with a suffix become pre-releases. It waits until the installer serves the new version.
6. **Boards.** Update each authorized board separately. Use `python3 scripts/ota-update.py <ip> build/release/<tag>/candidate-input-<chip>`. It reads `running_offset` first, installs the application only and keeps the settings. Compare the configuration before and after.

v0.1.0-beta.3 was the exception: its images came from `scripts/local-ci.sh full`, because the public repository then skipped the CI packaging jobs.

Publishing the release runs `.github/workflows/pages.yml`. It checks out the tag, downloads the ten images and runs `python3 scripts/package-installer.py --site <images> <output>`, which rebuilds the five-target installer and rejects any image that does not match the tag's version, commit, partition layout or chip. The result is deployed to https://robertoamd90.github.io/switchbot-keypad-access-control/. To republish an existing release, run the workflow manually with its tag. The `github-pages` environment accepts deployments from `main` and from `v*` tags. `scripts/local-ci.sh full` and the CI qualification job run the same `--site` step and browser test.

## Host validation

```sh
scripts/test-host.sh
```

Requires CMake, Git, Python 3 and a C11 Clang/GCC toolchain. The script verifies IDF_PATH/SKAC_MBEDTLS_SOURCE or fetches the exact SDK crypto submodule into an external temporary cache; first use therefore needs network access unless a verified source is supplied. The tests use strict warnings, ASan and UBSan; CTest reports configuration, storage, hardware, policy, executor, console, real-crypto, internal authentication and protected-owner suites. Authentication includes real 600000-iteration derivations, so sanitizer runs take longer than pure state tests. Neither links IDF nor uses hardware. Assertions remain enabled even in optimized builds. Storage tests use an explicit atomic-per-key fake backend with injected failures; they do not establish physical NVS behavior.

## CI and provenance

Validation runs host sanitizer tests, both candidate builds and bundle/browser checks, plus [ESP32-S3](evidence/ESP32_S3_QUALIFICATION.md), [ESP32-C6](evidence/ESP32_C6_QUALIFICATION.md) and [ESP32-C5](evidence/ESP32_C5_QUALIFICATION.md) build and image checks and the separate five-target qualification installer. Checkout is pinned by commit, the SDK image by digest and permissions are read-only. The workflow performs no deployment or release. Host tests use verified pinned cJSON and crypto sources. Native dependency locks live in `config/locks`. For browser tests with synthetic APIs see [the browser test instructions](../tests/browser/README.md).

The firmware and installer license inventory is tracked in [PROVENANCE.md](PROVENANCE.md) and [third-party notices](../THIRD_PARTY_NOTICES.md). The optional owner storage and advanced auth worker are historical research outside V1 startup. For the older foundation layout and its implementation record, see `7827276:docs/DEVELOPMENT.md` in Git and the [historical checkpoint records](history/IMPLEMENTATION_LOG.md#historical-checkpoint-records). Current configuration, storage and migration are described in [API contracts](API_CONTRACTS.md#configuration-history-and-recovery).

Development-only HTTP and BLE fixtures run only on explicitly authorized lab images and devices. Keep both options off in a normal package. Use a separate build root for fixture images. Preserve saved configuration on configured devices.
