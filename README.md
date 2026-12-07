# SwitchBot Keypad Access Control (SKAC)

**Your keypad. Your rules.**

Open-source standalone access control firmware for SwitchBot Keypad, powered by ESP32. Local credentials, GPIO relays, MQTT and web configuration.

## Status

SKAC is a native ESP-IDF development prototype for **SwitchBot Keypad Touch**. It supports guided association, local credential mappings, GPIO ON/OFF/TOGGLE/PULSE, optional MQTT publications and HTTP requests, persistent access history, live diagnostics, scoped backups and application OTA. Use the SwitchBot app to enroll or remove physical credentials. SKAC manages the controller's local mappings and actions.

Configuration follows [ADR-033](docs/DECISIONS.md#adr-033--four-configuration-domains). The board template describes GPIO exposure, reservations and optional LED/button roles. **Outputs** describes installation wiring. **Actions** defines behavior and pulse duration. **Keypads** assigns authorization. Outputs reports the commanded level and pulse state. Physical relay feedback requires a separate input.

The private beta candidate targets **ESP32 and ESP32-C3** on the 4 MB `4m-dev-v2` layout. Bench evidence includes Wi-Fi and keypad association, C3 fingerprint events, live diagnostics and compatible OTA on both controllers. **ESP32-S3, ESP32-C6 and ESP32-C5** are build-validated and await hardware acceptance. [Hardware and limits](docs/HARDWARE.md)

Start with the [quickstart](docs/BETA_QUICKSTART.md). Install from the **[web installer](https://robertoamd90.github.io/switchbot-keypad-access-control/)** in desktop Chrome or Edge: it detects the chip and writes the full firmware. The [releases](https://github.com/robertoamd90/switchbot-keypad-access-control/releases) also provide one full image and one OTA image per chip. Use **application OTA** for an existing compatible controller. Firmware, installer and packaging are under private development. The [beta roadmap](docs/ROADMAP.md) covers the candidate bundle, hardware acceptance and distribution authorization.

The embedded interface uses local HTTP on a trusted LAN or configuration AP. Local authentication is optional and off by default. Keep the interface off the public internet. The [security boundaries](docs/SECURITY.md) explain credential redaction, manufacturer-native verification limits and OTA integrity checks.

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

- [Builds and local installer packaging](docs/DEVELOPMENT.md)
- [Beta roadmap](docs/ROADMAP.md), [implementation evidence](docs/IMPLEMENTATION_STATUS.md) and [open items](docs/OPEN_QUESTIONS.md)
- [Architecture](docs/ARCHITECTURE.md), [API contracts](docs/API_CONTRACTS.md) and [decisions](docs/DECISIONS.md)
- [Provenance](docs/PROVENANCE.md), [protocol research](docs/PROTOCOL_RESEARCH.md) and [historical Phase 0 report](docs/PHASE0_REPORT.md)
- [Project agent instructions](AGENTS.md) and [agent entry point](CODEX_START.md)

## License and contributions

SKAC-authored material is GPL-3.0-only; see [LICENSE](LICENSE) and [licensing policy](LICENSE_POLICY.md). This does not license third-party material with unresolved rights. Wi-Fi/AP/authentication, HTTP helpers/UI styling and the diagnostic ring adapt GPL-licensed BBB source with [notices](THIRD_PARTY_NOTICES.md); no unlicensed bridge source or fixtures are imported. Contributions must document ownership and compatible licensing. This is an **independent implementation with documented provenance**, not a formally separated clean-room process. The repository remains private during bootstrap; public distribution and releases need separate approval and security/licensing gates.

### Project Origins & Acknowledgements

SwitchBot Keypad Access Control (SKAC) is an independent open-source project inspired by the work of [Pierluigi Zagaria](https://github.com/pierluigizagaria) and his [SwitchBot Keypad Bridge](https://github.com/pierluigizagaria/switchbot-keypad-bridge), which demonstrated the feasibility of using SwitchBot keypads independently of a physical SwitchBot Lock.

SKAC is designed as a separate project, not as a fork or port of SwitchBot Keypad Bridge. Its goal is to deliver a standalone access control platform through an independently developed protocol implementation and a native ESP-IDF architecture.

Its firmware infrastructure is intended to build upon selected components of [BluButtonBridge](https://github.com/robertoamd90/blu-button-bridge), respecting its GPL-3.0 license.

We gratefully acknowledge Pierluigi and the contributors to the original project for their research and inspiration.

SKAC is an independent community project and is not affiliated with or endorsed by SwitchBot.
