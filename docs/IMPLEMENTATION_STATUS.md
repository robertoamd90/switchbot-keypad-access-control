# Implementation status

Current state of the firmware and its evidence. Update this page when a release or an acceptance changes it. The chronological record of every earlier checkpoint is in the [implementation log](history/IMPLEMENTATION_LOG.md).

**Latest release:** [v0.1.0-beta.6](releases/v0.1.0-beta.6.md): the web interface cannot be framed by other sites, and an interrupted save cannot lock the administrator out. ESP-IDF v6.0.3 (`76f5ded`), 4 MB `4m-dev-v2` layout.

## Features

| Area | Implemented | Hardware evidence |
| --- | --- | --- |
| Setup | Configuration AP, Wi-Fi scan and handoff, optional local authentication (off by default), configurable NTP, recovery AP | ESP32 and C3 bench boards |
| Keypads | Guided Keypad Touch association through the SwitchBot account, manufacturer-native verification, per-device pairing generations, Suspend/Resume, local removal | Touch association, fingerprint, PIN and NFC events on the bench; one physical keypad only |
| Access profiles | 16 shared profiles of up to four actions with OK/KO/ALWAYS conditions and an optional schedule; each credential, Lock button included, uses one profile; per-keypad Default access for credentials without their own entry, which saved credentials can also follow (ADR-045); access schedules with a POSIX time zone, single-use credentials | [Phase B physical acceptance](evidence/phase-b/README.md#physical-acceptance-b6-2026-12-07), 2026-12-07 |
| Outputs and actions | Runtime board template, outputs, GPIO ON/OFF/TOGGLE/PULSE, optional MQTT, HTTP Request actions with `${…}` variables, saved-action Manual Test. Unreleased: multi-line MQTT payloads up to 2048 bytes (ADR-046) | Bench actions and MQTT on both boards; isolated electrical checks still open; long MQTT payloads not yet run on a board |
| State | Compact access backup/restore, redacted device settings backup, persistent paged history, live diagnostics (SSE) | Bench persistence across OTA and reboot |
| Delivery | Application-only OTA with health confirmation and rollback, ten release images, [web installer on GitHub Pages](https://robertoamd90.github.io/switchbot-keypad-access-control/) | OTA on both bench boards; first browser USB install on a spare board still open |

**Access profiles and Default access** ([ADR-045](DECISIONS.md#adr-045--access-profiles-and-per-keypad-default-access)), released in v0.1.0-beta.5. Host, browser and native build checks pass; [resource measurements](evidence/ACCESS_PROFILES_RESOURCES.md). Running on the bench and production controllers since 2026-12-17; first physical Default access tests by the maintainer passed. SKAP v9 / access JSON schema 8: earlier configurations fail closed (ADR-042). Unreleased: SKAP v10 (ADR-046).

Automated checks at the release: 80 host tests with ASan/UBSan, the embedded UI lifecycle test in Chrome, the installer browser test, the packaging suite and native builds for all five chips (`scripts/local-ci.sh full`, and the GitHub validation run on `main`).

## Chips

| Chip | Status |
| --- | --- |
| ESP32 | Tested on the Relay AC X2 bench board, including the Phase B physical acceptance |
| ESP32-C3 | Tested on the SuperMini bench board with a real keypad and MQTT. An [11-hour soak](evidence/phase-b/README.md#c3-overnight-soak-2026-12-0708) on v0.1.0-beta.2 showed no leak or cumulative fragmentation. The heap fragments after several SwitchBot cloud logins in one boot ([R1](RESOURCE_PLAN.md#closure-and-residual-issues), accepted limit) |
| ESP32-S3, ESP32-C6, ESP32-C5 | Built and image-checked only. Released so volunteers can test them ([S3](evidence/ESP32_S3_QUALIFICATION.md), [C6](evidence/ESP32_C6_QUALIFICATION.md), [C5](evidence/ESP32_C5_QUALIFICATION.md)) |

## Known limits

The [v0.1.0-beta.1 known limits](releases/v0.1.0-beta.1.md#known-limits) still apply: no data compatibility between builds yet (ADR-042), the C3 heap limit (R1), no verification of MQTT over TLS with a private CA (R3) and the hardware checks not yet done.

## Where to find more

- Next work and acceptance criteria: [roadmap](ROADMAP.md). Unresolved items: [open points](OPEN_QUESTIONS.md).
- Measurements and acceptance records: [evidence](evidence/).
- Bench rule: the boards run whichever slot the last OTA chose. Read `GET /api/system` → `running_offset` before any USB maintenance.
