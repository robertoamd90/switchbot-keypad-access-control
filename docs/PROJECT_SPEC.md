# Project specification

Status: accepted product requirements; platform foundation in progress (see IMPLEMENTATION_STATUS.md for actual implementation evidence). Designs and numeric budgets elsewhere are provisional unless explicitly marked accepted. Vocabulary is defined in CODEX_START.md.

## Scope and success

SKAC is an ESP32 appliance turning an initially supported SwitchBot Keypad Touch into a standalone access-control and automation system. The physical keypad recognizes credentials; the ESP32 interprets supported events, resolves local credential references, authorizes rules and executes actions. No raw PINs, biometric templates or NFC authentication secrets are to be stored without a verified necessity and separate review. Other keypad models are outside the first interoperability milestone.

The normal intended journey is browser flash → connect → Wi-Fi setup → keypad association → authorized learning of an existing credential → name it → explicitly configure outputs → assign rules → monitor history → OTA. No YAML, user compilation or Home Assistant is required for normal use. Browser installation and all runtime functions are planned, not delivered.

## Accepted capabilities

| Area | Requirement |
| --- | --- |
| Platform | Native ESP-IDF; no ESPHome; modular, maintainable, bounded resource use |
| Local core | Credential resolution, default-deny rules, physical GPIO actions independent of all network services |
| Keypad | Touch first; PIN, fingerprint, NFC references and distinct Lock event subject to verified protocol behavior |
| Hardware | Runtime pins/polarities/modes/pulses/names/safe startup; optional LED/button; data templates |
| Actions | Multiple ordered GPIO pulse/state and optional MQTT publish actions per rule |
| Administration | Authenticated embedded desktop/mobile web UI; validated REST operations; protected learning/reset/OTA |
| Storage | Versioned configuration, migrations, recoverable writes, protected secrets and redacted backups |
| Observability | Separate bounded diagnostic logs and structured access history; honest time quality |
| Delivery | Binaries by SoC/memory/layout, browser installer, compatible OTA with recovery |
| Integration | MQTT optional; Home Assistant observer/discovery only in M9 |

After provisioning, keypad/relay operation must continue with MQTT, Home Assistant, internet, Wi-Fi AP, router and web clients absent, individually and together. Define and measure processing bounds before claiming this acceptance criterion. Provisioning may depend on cloud/account access; do not advertise completely cloud-free provisioning.

## Administration surfaces

Dashboard: firmware, keypad, Wi-Fi/MQTT status, battery if verified, recent access and diagnostics. Keypad: protected provisioning, association information, reconfigure/unlink/reset. Credentials: references, labels, methods, enable/disable, learning, rule links and optional person identity. Rules/actions: GPIO/MQTT associations, ordering and validation. Hardware: detected target, templates and pin/conflict explanations. Wi-Fi: provisioning/status/recovery AP. MQTT: optional broker/status/authentication. Access History: decisions/outcomes/filtering/retention. System: firmware, OTA, redacted backup/restore, console and reset options.

Protect every administrative change; avoid unauthenticated administration on untrusted networks. Never return stored secret values in APIs, logs or default exports. Learning requires admin authorization, captures only a recognized reference and grants no access. Reference lifecycle and slot reuse must be verified; a slot is not a permanent person identifier.

## Safety and independence

Invalid, unauthenticated, ambiguous or unsupported events must never authorize physical actions. Protocol code emits normalized validated events and has no GPIO/MQTT/rule authority. Network/storage clients cannot block the local execution path. No arbitrary outputs are enabled on first boot. Account for pre-firmware electrical behavior; physical wiring and suitable relay hardware are deployment requirements.

Independent implementation with documented provenance. Reference A/A2 are research-only until rights are established; BBB reuse is selective and GPL-compliant. The mandatory README acknowledgement is permanent. Repository private, no releases or production deployment in Phase 0. No implementation or hardware/security compatibility claim follows from these requirements.
