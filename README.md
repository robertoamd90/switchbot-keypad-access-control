# SwitchBot Keypad Access Control (SKAC)

**Your keypad. Your rules.**

Open-source standalone access control firmware for SwitchBot Keypad, powered by ESP32. Local credentials, GPIO relays, MQTT and web configuration.

## Status

**Diagnostic beta prototype: BBB AP/web/Wi-Fi plus independent Touch association/event code. Real Touch association is not yet verified; no access-control release.**

The native ESP-IDF firmware now reuses BBB Wi-Fi/AP, authentication and HTTP/UI infrastructure. It supports optional administrator settings, Wi-Fi settings, BBB handoff/recovery and a guided Touch account/device/progress/test wizard, with stored secrets omitted from exports. Authentication is optional and disabled by default, matching BBB; configuring Wi-Fi does not require an account. Local HTTP requires a trusted network and provides no transport confidentiality.

Actual evidence: ESP32/C3 builds and 26 host cases pass, including external GCM known-answer self-tests and synthetic protocol/cloud/HTTP failure cases. An authorized ESP32-C3 SuperMini (rev v0.4, 4 MB) has been flashed; serial boot confirms AP/DHCP/server startup, and an isolated real HTTP test passed optional-auth enable/login/reboot/disable/reboot checks. Native BLE startup, GCM roundtrip/bad-tag rejection and active scan completion also pass on that C3. Native Wi-Fi scanning also passes (10 networks found; SSIDs not logged). Isolated browser checks cover BBB navigation/theme, search/select/error recovery, optional-auth UX, guided named-device selection with visible MAC, progress/credential-test states and BBB handoff. External-client Wi-Fi provisioning/recovery and real Touch association remain pending; the maintainer reached the first page from a separate client. This is not a general board-compatibility or production-safety claim.

For this lab prototype, connect to `SKAC-<AP MAC suffix>` (the connected device uses `SKAC-C1E085`) with the shared factory AP password `12345678`, then open `http://192.168.4.1`. Wi-Fi setup is immediately available. HTTP authentication can be explicitly enabled in its settings section; new passwords must be entered twice and can be shown before saving. The shared AP default is for trusted isolated setup and is not a per-device secret. The BBB-derived Wi-Fi tab searches nearby networks automatically, supports tap-to-select, explicit rescan, saved-credential clearing, AP settings and runtime AP controls. System contains theme and optional authentication settings.

After provisioning, the intended local credential/rule/relay path must work without Wi-Fi, router, internet, MQTT, HA or web clients. Existing hardware validation, registry/planner/executor and diagnostics are retained for integration after the Touch event prototype. No configured relay is driven by this firmware. Touch protocol/provisioning and twelve-event diagnostic RAM history now have independent provisional implementations; actual keypad events are still pending hardware proof. Learning/actions, MQTT, persistent access history, OTA and installer remain planned. Home Assistant and advanced custom auth/owner/worker/security provisioning remain deferred. No certificate or custom USB ownership is required for V1; cloud-free Touch provisioning is unverified.

See [beta setup and current limitations](docs/BETA_QUICKSTART.md).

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
