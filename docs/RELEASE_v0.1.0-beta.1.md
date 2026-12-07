# SKAC v0.1.0-beta.1 (private release)

Firmware `0.1.0-beta.1+4m-dev-v2`, ESP-IDF `v6.0.3` at `76f5dedd9950a3012fee8fb7d5586df21fc67802`, 4 MB `4m-dev-v2` layout.

This is a private milestone for the maintainer: the repository is private, and nothing in this release is distributed to others. The [distribution gates](DISTRIBUTION.md#remaining-release-gates) still apply before anyone else receives it.

## What is included

- Everything in the [earlier private beta candidate](BETA_CANDIDATE_7BC077C.md):
  - guided Keypad Touch association;
  - local credential mappings;
  - runtime outputs, ON/OFF/Toggle/Pulse actions and optional MQTT;
  - NTP, history, diagnostics, backup and application-only OTA;
  - Web Serial installation.
- Optional HTTP Request actions, with the notification variables of ADR-038.
- **Phase B** ([design](PHASE_B_DESIGN.md), ADR-041):
  - access schedules in the controller time zone;
  - single-use credentials;
  - per-action conditions (OK, KO, ALWAYS);
  - the Lock button as a credential;
  - keypad Suspend/Resume.
- **From the physical acceptance:**
  - visible error banners, with "Not saved" for refused saves;
  - a single Suspended state badge delivered with each keypad card;
  - an Associate button that waits for the Bluetooth search;
  - a clock card that shows the saved zone (UTC when unset), lists the browser zone first and shows each zone's UTC offset;
  - time zones with daylight time must include their transition rules.

## Evidence

- **Local CI.** `scripts/local-ci.sh full` passed:
  - 79 host tests;
  - the embedded UI lifecycle test in Chrome;
  - ESP32 and ESP32-C3 candidates, with S3, C6 and C5 qualification builds;
  - both installers.
- **Application images.** ESP32: 1,383,088 B. ESP32-C3: 1,470,048 B.
- **Physical acceptance (2026-12-07)** on the two bench boards ([evidence](evidence/phase-b/README.md#physical-acceptance-b6-2026-12-07)):
  - allowed, disabled, schedule, single-use, Suspend/Resume, `no_rule` and KO/ALWAYS decisions;
  - extreme stress (cloud login, broker restart) with no reset and no allocation failure;
  - the C3 real keypad path with MQTT up.
- **Resources.** ADR-040 [residual issues](RESOURCE_PLAN.md#closure-and-residual-issues):
  - R5 closed;
  - R1 accepted as a documented C3 limit;
  - R2 recorded as an observation.

## Known limits

- **No data compatibility between builds yet** (ADR-042, maintainer decision 2026-12-07).
  - A later firmware may change the stored format.
  - The board then has to be reconfigured, or a compatible backup restored. Bearer tokens must be re-entered.
  - This obligation starts with the first public release to external users, not with this private release.
- **C3 with MQTT (R1).**
  - Access and saves are unaffected.
  - After several SwitchBot cloud logins in one boot, the heap is fragmented. An HTTPS action could then fail until the next restart. This has not been observed.
- **MQTT over TLS with a private CA cannot be verified (R3).**
- **Hardware checks not yet done.** The [isolated acceptance matrix](ROADMAP.md#3-accept-that-same-candidate-on-isolated-hardware) still needs:
  - spare-board Web Serial installation;
  - electrical and offline relay checks;
  - a second keypad;
  - the S3, C6 and C5 targets.
- **Unverified scoped check:** the `localtime_r` allocation counter. No allocation failure was seen on either board.

## Assets

- **Installer.** The release ships the five-target Web Serial installer (`installer-all-boards`) and one OTA image per chip, from the same validation run.
- **Hardware status.** ESP32 and ESP32-C3 are tested on hardware. ESP32-S3, ESP32-C6 and ESP32-C5 are built and image-checked only; they are included so volunteers can test them (maintainer decision 2026-12-07).

## Install and recover

- **Install and recovery.** Follow the [quickstart](BETA_QUICKSTART.md#install-or-update), and read [recovery](BETA_QUICKSTART.md#recover-after-installation-or-update) before changing an existing device.
- **Bench boards.** On a bench board already running SKAP v8, an application-only OTA keeps the configuration.
- **Security.** Local HTTP administration is for a trusted network; see the [security boundaries](SECURITY.md).
