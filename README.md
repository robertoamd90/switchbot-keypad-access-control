# SwitchBot Keypad Access Control (SKAC)

**Your keypad. Your rules.**

Open-source standalone access control firmware for SwitchBot Keypad, powered by ESP32. Local credentials, GPIO relays, MQTT and web configuration.

## Status

**Development appliance prototype; no production access-control release.** Native ESP-IDF, standalone operation and a BBB-based embedded interface, with optional local authentication off by default.

The prototype includes guided account-matched Touch association, individual keypad pages with controller-local removal, detected credential references with names and multiple action assignments, board templates separate from installation outputs (Outputs page), ON/OFF/TOGGLE/PULSE and optional MQTT actions, saved-action Manual Test, persistent bounded access history, redacted live diagnostic console, compact access backup/restore/reset and reviewed nonsecret device-settings restore, and manual OTA. Enhanced fingerprint IDs remain separate and can be assigned to the same actions; the warning appears at fingerprint/action configuration. Outputs shows commanded output status, not relay feedback.

Configuration has four domains ([ADR-033](docs/DECISIONS.md)): the [schema-4 board template](docs/HARDWARE.md) describes how the board is built (exposure/reservations, optional LED/button); Outputs lists what is connected; Actions defines what outputs do and owns pulse duration; Keypads decides who triggers actions. The generic SuperMini template contains no outputs. Legacy profile migration preserves compatible wiring and moves pulse duration to actions. No template, role or output is automatically enabled on an existing controller.

Current build targets are ESP32 and ESP32-C3 with the 4 MB `4m-dev-v2` layout. C3 supports 64 saved credential mappings plus four Lock assignments; ESP32 supports 128 plus four. Both provide 32 shared actions; full-load hardware acceptance remains pending. The private browser installer packages precompiled images by chip, with GPIO/templates configured on the device. No board-pin firmware variants, ESPHome dependency, Home Assistant dependency, mandatory certificates or custom USB ownership are introduced. S3/C6/additional chips require their own build and hardware validation.

Actual evidence and limitations are in [IMPLEMENTATION_STATUS.md](docs/IMPLEMENTATION_STATUS.md). An authorized ESP32-C3 SuperMini has demonstrated saved Wi-Fi reconnection, Touch fingerprint events/battery, native action-settings persistence, SSE and an actual inactive-slot OTA with Wi-Fi/association retained; malformed-layout and truncated images were rejected. Host tests exercise supported cryptography, default denial, local planning/execution, MQTT-failure independence and configuration recovery. Compilation and these tests do not prove physical relay safety, all credential methods, simultaneous multiple keypads or the complete outage/power-loss matrix.

First setup: connect to the device's configuration AP (`SKAC-<MAC suffix>`, shared lab default password `12345678`) and open `http://192.168.4.1`. Existing saved Wi-Fi is retained during compatible application/OTA updates. Local HTTP requires a trusted network and has no transport confidentiality. PIN values, biometrics, account passwords/tokens and pairing keys are not ordinary exports or diagnostic logs. Manufacturer-native verification has documented limitations; no full replay-protection or signed-publisher guarantee is claimed.

Use [the prototype quickstart](docs/BETA_QUICKSTART.md). For the private local installer, build both targets and run `python3 scripts/package-installer.py`; generated binaries stay outside Git. No public installer, Pages deployment or release has been published. Use the SwitchBot app to manage credentials stored on the keypad. SKAC manages local mappings and actions. Further hardware validation and optional HA integration remain in the [roadmap](docs/ROADMAP.md).

## Network and clock

Set the **NTP server** under **System → Wi-Fi & AP → Clock synchronization**. The default is `pool.ntp.org`. Enter a hostname or a private LAN IPv4 address to use a local server. The controller synchronizes when it joins Wi-Fi and periodically while connected. A custom server is used exclusively. The setting is included in the redacted device settings backup and can be restored without reconnecting Wi-Fi.

For SwitchBot account association, allow the controller to reach these destinations.

| Destination | Transport |
| --- | --- |
| `account.api.switchbot.net` | TCP 443 |
| `wonderlabs.<region>.api.switchbot.net` (region returned by the account profile) | TCP 443 |
| Configured NTP server | UDP 123 |
| Configured DNS resolver | TCP/UDP 53 |

SwitchBot HTTPS authentication requires a valid clock for certificate verification. Normal BLE access decisions and GPIO actions work without Internet access or a synchronized wall clock. History uses its existing uptime fallback until wall-clock time is available.

## Start here

- [Current V1 recovery plan](docs/V1_RECOVERY_PLAN.md): KISS, actual BBB reuse, AP/web then Touch interoperability. HTTPS/certificate installation/custom USB ownership/eFuse provisioning are not mandatory V1.

- [Development and build instructions](docs/DEVELOPMENT.md), [implementation status](docs/IMPLEMENTATION_STATUS.md) and [final-review register](docs/OPEN_QUESTIONS.md).
- [Historical Phase 0 delivery report](docs/PHASE0_REPORT.md).

- [Project specification](docs/PROJECT_SPEC.md), [architecture](docs/ARCHITECTURE.md) and [decisions](docs/DECISIONS.md).
- [Pinned reference analysis](docs/REFERENCE_ANALYSIS.md), [provenance](docs/PROVENANCE.md) and [protocol research](docs/PROTOCOL_RESEARCH.md).
- [Security and release blockers](docs/SECURITY.md), [hardware](docs/HARDWARE.md) and [open questions](docs/OPEN_QUESTIONS.md).
- [Roadmap and acceptance criteria](docs/ROADMAP.md), [validation](docs/VALIDATION.md), [provisional contracts](docs/API_CONTRACTS.md) and [workflow](docs/WORKFLOW.md).
- Agents must read [AGENTS.md](AGENTS.md) and [CODEX_START.md](CODEX_START.md).

## License and contributions

SKAC-authored material is GPL-3.0-only; see [LICENSE](LICENSE) and [licensing policy](LICENSE_POLICY.md). This does not license third-party material with unresolved rights. Wi-Fi/AP/authentication, HTTP helpers/UI styling and the diagnostic ring adapt GPL-licensed BBB source with [notices](THIRD_PARTY_NOTICES.md); no unlicensed bridge source or fixtures are imported. Contributions must document ownership and compatible licensing. This is an **independent implementation with documented provenance**, not a formally separated clean-room process. The repository remains private during bootstrap; public distribution and releases need separate approval and security/licensing gates.

### Project Origins & Acknowledgements

SwitchBot Keypad Access Control (SKAC) is an independent open-source project inspired by the work of [Pierluigi Zagaria](https://github.com/pierluigizagaria) and his [SwitchBot Keypad Bridge](https://github.com/pierluigizagaria/switchbot-keypad-bridge), which demonstrated the feasibility of using SwitchBot keypads independently of a physical SwitchBot Lock.

SKAC is designed as a separate project, not as a fork or port of SwitchBot Keypad Bridge. Its goal is to deliver a standalone access control platform through an independently developed protocol implementation and a native ESP-IDF architecture.

Its firmware infrastructure is intended to build upon selected components of [BluButtonBridge](https://github.com/robertoamd90/blu-button-bridge), respecting its GPL-3.0 license.

We gratefully acknowledge Pierluigi and the contributors to the original project for their research and inspiration.

SKAC is an independent community project and is not affiliated with or endorsed by SwitchBot.
