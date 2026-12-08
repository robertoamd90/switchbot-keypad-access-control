# SKAC private beta candidate notes

Firmware `0.1.0+4m-dev-v2`, source `7bc077ce4301dc1bca4e647f409809f3c28f5c83`, ESP-IDF `v6.0.3` at `76f5dedd9950a3012fee8fb7d5586df21fc67802`. This is a companion to the original [private candidate archive](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46756574432/artifacts/15546355139).

## What is included

- Guided SwitchBot Keypad Touch association, local credential mappings and Lock assignments, runtime outputs, and ON/OFF/Toggle/Pulse and optional MQTT actions. Physical credential enrollment and deletion stay in the SwitchBot app.
- Configurable NTP, access history, live diagnostics, scoped configuration backup and application-only OTA.
- Stability fixes for optional MQTT initialization, manual MQTT Test scheduling, AP startup and history persistence, along with bounded association responses and RAM reductions.
- Web Serial fresh installation and separately named OTA images for ESP32 and ESP32-C3 on the 4 MB `4m-dev-v2` layout. Board templates are configured on the controller.

## Evidence and support scope

The [private validation run](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46756574432) passed 72 host tests, nine packaging tests, both target builds and the installer browser check. The delivered archive passed the file, manifest, image and partition verification after download. Use its `sha256.json` for transfer integrity and compare the running ELF SHA-256 from `GET /api/system` with that target's entry in `build-metadata.json`. Build output from the same commit on another machine may carry a different ELF digest.

| Target | CI application image | Existing bench evidence on earlier firmware |
| --- | ---: | --- |
| ESP32, at least 4 MB | 1,342,144 B | Relay AC X2, ESP32-D0WD-V3 rev. 3. Boot, LAN, retained pairing and compatible OTA. |
| ESP32-C3, at least 4 MB | 1,427,552 B | SuperMini, ESP32-C3 rev. 0.4. AP/LAN, Touch fingerprint and battery, retained pairing and compatible OTA. |

The exact candidate still needs the spare-board browser USB, isolated electrical, offline relay, credential methods, multi-keypad, populated resource and recovery acceptance recorded in the [roadmap](../ROADMAP.md#3-accept-that-same-candidate-on-isolated-hardware). Supported software limits are in [API contracts](../API_CONTRACTS.md#resource-limits). The chip build targets and named bench devices define the current evidence boundary.

## Install and recover

Use the [quickstart](../BETA_QUICKSTART.md#install-or-update) for localhost Web Serial on a spare board or application-only OTA on a compatible existing controller. Read [recovery](../BETA_QUICKSTART.md#recover-after-installation-or-update) before changing an existing device. Full flash may erase settings and compatible OTA intentionally pauses outputs and reboots.

Local HTTP administration is for a trusted network, with authentication off until explicitly enabled and no transport confidentiality. Setup needs SwitchBot account access and a valid clock for HTTPS. Normal local access is designed to operate without cloud or NTP after setup. Native keypad verification has manufacturer-protocol limits. MQTT submission is unconfirmed and ordinary backups omit passwords and pairing keys. OTA verifies integrity and compatibility without publisher authentication. See the [security boundaries](../SECURITY.md), [private reporting procedure](../SECURITY.md#private-vulnerability-reporting) and [distribution gates](../DISTRIBUTION.md#remaining-release-gates).
