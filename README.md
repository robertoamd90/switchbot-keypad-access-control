# SwitchBot Keypad Access Control (SKAC)

**Your keypad. Your rules.**

Open-source standalone access control firmware for SwitchBot Keypad, powered by ESP32. Local credentials, GPIO relays, MQTT and web configuration.

## Status

**Development: platform foundation in progress. No interoperable access-control firmware is released.** This independent repository contains architecture documentation and native ESP-IDF configuration, GPIO validation, diagnostics and local policy/execution components. Hardware compatibility and protocol security have not been demonstrated by SKAC. Do not use it on a production access system.

The accepted direction is a native ESP-IDF appliance with initial SwitchBot Keypad Touch scope. After provisioning, local authorization and physical relay actions must work without Wi-Fi, a router, internet, MQTT, Home Assistant or web clients. Provisioning may require a SwitchBot account/internet; cloud-free provisioning is unverified.

Planned capabilities include browser installation, authenticated web provisioning, named PIN/fingerprint/NFC credential references, local rules, runtime GPIO configuration, optional MQTT, bounded access history/diagnostics and OTA without recompilation. The current runtime reads nonsecret configuration and leaves every output disabled. Local planning/execution components are tested with synthetic events and providers; an internal owner/password/session core is tested but not activated; a static authentication worker is created blocked without jobs; a protected owner-store adapter remains closed on unprovisioned devices; fixed boot diagnostics use an audited BBB ring adaptation. Keypad interoperability, network administration and physical output integration are not implemented. Home Assistant integration is deferred. Current V1 priorities are configuration AP and BBB-derived local HTTP UI, then Touch association/event display; advanced authentication/owner/worker code is deferred.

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

SKAC-authored material is GPL-3.0-only; see [LICENSE](LICENSE) and [licensing policy](LICENSE_POLICY.md). This does not license third-party material with unresolved rights. The diagnostic ring adapts selected GPL-licensed BBB source with [notices](THIRD_PARTY_NOTICES.md); no unlicensed bridge source or fixtures are imported. Contributions must document ownership and compatible licensing. This is an **independent implementation with documented provenance**, not a formally separated clean-room process. The repository remains private during bootstrap; public distribution and releases need separate approval and security/licensing gates.

### Project Origins & Acknowledgements

SwitchBot Keypad Access Control (SKAC) is an independent open-source project inspired by the work of [Pierluigi Zagaria](https://github.com/pierluigizagaria) and his [SwitchBot Keypad Bridge](https://github.com/pierluigizagaria/switchbot-keypad-bridge), which demonstrated the feasibility of using SwitchBot keypads independently of a physical SwitchBot Lock.

SKAC is designed as a separate project, not as a fork or port of SwitchBot Keypad Bridge. Its goal is to deliver a standalone access control platform through an independently developed protocol implementation and a native ESP-IDF architecture.

Its firmware infrastructure is intended to build upon selected components of [BluButtonBridge](https://github.com/robertoamd90/blu-button-bridge), respecting its GPL-3.0 license.

We gratefully acknowledge Pierluigi and the contributors to the original project for their research and inspiration.

SKAC is an independent community project and is not affiliated with or endorsed by SwitchBot.
