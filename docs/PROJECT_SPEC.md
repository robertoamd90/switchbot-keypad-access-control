# Project specification — current V1 scope

Accepted maintainer correction, superseding conflicting pre-recovery requirements (ADR-019). Actual implementation evidence remains in IMPLEMENTATION_STATUS.md; planned features below are not delivered claims.

SKAC is a practical standalone ESP32 controller for SwitchBot Keypad Touch. Native ESP-IDF, no ESPHome or Home Assistant dependency. The keypad recognizes credentials; SKAC identifies their supported references, authorizes local rules and drives configured relays. MQTT is an optional action channel. Home Assistant is deferred.

The normal journey is flash → configuration AP → local web page → configure Wi-Fi/device and optional authentication → associate Touch → recognize and name credential references → configure runtime outputs/rules → monitor/update. No certificate installation, custom USB ownership, advanced hardware security provisioning, YAML or custom compilation is required for normal use. Browser installer comes after the first working prototype.

## Required V1 capabilities

- BBB-based Wi-Fi, configuration/recovery AP, local HTTP with optional BBB-style authentication and mobile/desktop embedded UI.
- Independent Touch protocol interoperability and available cryptographic verification, with method/reference display. PIN/fingerprint/NFC, Lock and battery are supported only where verified; store no raw PIN/biometric/NFC secrets without demonstrated need and separate review.
- Multiple Keypad Touch associations are an early V1 design requirement; events/credentials are scoped by keypad and pairing generation. Initial software bounds are four associations/three BLE links, pending physical multi-device validation.
- Enhanced fingerprints may produce two IDs: manually map both to the same action; grouping is optional and no additional cloud metadata import is planned.
- Local credential learning/labels/enabling, deterministic rules, direct GPIO pulse/state actions, optional MQTT actions.
- Chip-specific, board-agnostic runtime pins/polarity, optional LED/button, safe initialization and capability/conflict checks. ESP32/C3 initial validation targets; no untested hardware claims.
- Versioned/recoverable configuration; ordinary exports and logs omit stored secrets. Ordinary NVS is allowed with documented physical-access risk; encryption/eFuses are optional future hardening.
- Separate bounded diagnostics and access history; OTA and browser installer after core access functionality.

After provisioning, credential processing and relay actions must work with Wi-Fi, router, internet, MQTT, HA and web clients absent. Networking/history must not block local decisions. No arbitrary GPIO activation on first boot. Unknown, invalid or ambiguous events do not authorize actions; learning itself grants no access.

## Practical security and provenance

Local HTTP assumes a trusted LAN/AP and offers no transport confidentiality. Authentication is optional and off by default, as in BBB; Wi-Fi setup never requires a username/password. Explicit enablement protects administration; password changes require confirmation and a show-password control. No direct internet exposure. Preserve supported verification without insecure fallbacks; intrinsic manufacturer limitations are documented separately from SKAC bugs and deployment risks, and do not halt isolated interoperability development.

GPL-3.0-only for SKAC-authored/authorized compatible material. Extensive audited BBB adaptation is preferred. Bridge references supply interoperability facts, not unlicensed code to copy. Preserve acknowledgement and independent implementation with documented provenance; do not claim a formally separated clean room. Keep repository private; public distribution and production deployment require separate authorization.


## Required interaction baseline

BBB is the functional UI baseline: organized navigation/status/cards, network search and selection, AP controls/settings, theme and optional administration. Normal association is guided like the reference workflow: connect account, show nearby account keypads by friendly name with model/family and MAC, select, display actual progress/errors and test a credential. No manual MAC entry is required. These are required usability behaviors, not optional polish; implementing incrementally does not remove other accepted V1 capabilities.

Accepted hardware clarification (ADR-031, superseding conflicting ADR-028/030 details): editable schema-2 board templates own name/target/exposed GPIO/board reservations and optional `led:{gpio,active_low}` / `button:{gpio,active_low}`; null/omission means unassigned. Role setup/removal uses template Apply, without separate controls or a live peripheral operation. Templates contain no outputs/actions/timing. Hardware separately owns logical output wiring; Actions selects output names. Native checks enforce real SDK capabilities, actual flash/PSRAM and active driver ownership, with unavailable-pin reasons; no second hardcoded board blacklist or blanket strap/JTAG/UART ban. C3 uses native USB console (18/19 protected; 20/21 otherwise available), with ROM/older-bootloader electrical limits disclosed. Binaries stay per SoC/layout, and templates/new roles never auto-enable on an existing controller. Close the bounded correction after checkpoint `3b99012` before unrelated feature work, then follow the accepted roadmap under existing authorization; completed validation is tracked in IMPLEMENTATION_STATUS.md.
