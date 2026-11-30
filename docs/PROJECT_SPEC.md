# Project specification — current V1 scope

Accepted maintainer correction, superseding conflicting pre-recovery requirements (ADR-019). Actual implementation evidence remains in IMPLEMENTATION_STATUS.md; planned features below are not delivered claims.

SKAC is a practical standalone ESP32 controller for SwitchBot Keypad Touch. Native ESP-IDF, no ESPHome or Home Assistant dependency. The keypad recognizes credentials. SKAC identifies their supported references, authorizes local rules and drives configured relays. The SwitchBot app manages credentials stored on the keypad (ADR-034). MQTT is an optional action channel. Home Assistant is deferred.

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

Accepted configuration domains (ADR-033, superseding ADR-032 output ownership): board template = how the board is built; outputs = what is connected; actions = what outputs do; keypads = who triggers actions. Editable schema-4 board JSON (System → Hardware) is the only editor of board name/target/exposure/reservations and optional LED/button roles, and contains no outputs. Installation outputs `{name,gpio,active_low,enabled}` have a dedicated Outputs page with graphical create/edit/disable/delete and commanded status. Navigation: Keypads, Outputs, Actions, History, System. Actions reference names and support ON/OFF/TOGGLE/PULSE (1–60000 ms per action) or MQTT. Ordered commands may target the same output; PULSE sets ON and restarts its timer, while ON/OFF/TOGGLE cancel older timers. Preserve unaffected output states/deadlines on edits and migrate legacy outputs/durations explicitly. Manual Test invokes a saved action ID with current revision and explicit confirmation through the existing executor, never a draft; history origin is separate. Status is commanded state, not relay feedback. ADR-031 SDK capability/active-ownership checks remain; no hardcoded second blacklist or blanket strap/JTAG/UART ban. C3 uses native USB console (18/19 protected; 20/21 otherwise eligible), with ROM/older-bootloader electrical limits disclosed. The generic SuperMini template has no outputs; do not guess relay pins or auto-enable template changes on an existing controller. Evidence stays in IMPLEMENTATION_STATUS.md.
