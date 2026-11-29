# Revised V1 roadmap

ADR-019 supersedes the prior M0–M9 execution order. Existing completed code/tests remain useful evidence; no Phase 0 restart. Historical roadmap: history/PRE_V1_ROADMAP.md. Incremental implementation/testing/private commits/pushes/PRs are authorized after documentation recovery. Public releases/visibility changes/production deployment remain unauthorized. PR #10 is held as deferred optional work.

## V1-A — Configuration AP and usable local web

Adapt BBB Wi-Fi/AP/NVS helpers, HTTP server, embedded Wi-Fi/setup page and authentication. Keep outputs disabled and remove unrelated BBB device/board routes. Ordinary NVS and local HTTP are supported; no TLS/USB/eFuse prerequisites.

Acceptance includes the actual BBB usability baseline (ADR-023): organized status/navigation/cards/theme, Wi-Fi discovery/tap-to-select/rescan, AP settings/control and clear error/recovery behavior. A flat manual-SSID form is insufficient. ESP32/C3 compile; on named authorized lab hardware boot exposes configuration AP, page loads on mobile/desktop, admin setup and Wi-Fi save/reconnect work across reboot, failed STA credentials retain/recover configuration access. Default-off authentication permits configuration without credentials; when explicitly enabled, invalid/missing credentials deny. Password confirmation mismatch must not save; enable/login/reboot/disable/reboot must work without a factory reset. No stored secret echo/export; no arbitrary GPIO. Local AP operation requires no internet. C3 AP/web boot and optional-auth enable/login/two-reboot/disable results are obtained; external STA save/recovery/outage results remain pending.

## V1-B — Earliest useful Touch prototype

Independently implement association, BLE lifecycle and supported GCM verification from existing fork research; use diagnostic sinks. Display supported credential method/reference in the local UI, enforcing authentication when enabled. No relay authorization required to prove this milestone.

Acceptance: authorized named Touch model/firmware associates, at least one actually available credential method/reference is repeatedly displayed, failed verification/malformed messages produce no eligible access action, disconnect/reconnect works, and Wi-Fi/AP failure does not disable local event receipt. Record observed vs inferred fields and protocol limitations. Extend PIN/fingerprint/NFC/Lock only with evidence, no invented values. Branch authority and hardware/captures are scoped evidence needs, not a requirement to fix the manufacturer's protocol.

## V1-B2 — Multi-keypad foundation, before local access

Accepted maintainer priority: support inside/outside or separate-gate keypads now, before the rule engine is integrated. One bounded registry and one shared policy/executor, with per-keypad keys, sessions, pairing generations and event source. Initial software limits: four associations and three simultaneous BLE links; these are resource bounds, not physical compatibility claims. Existing single-device settings load without clearing Wi-Fi or requiring re-pairing.

Acceptance: synthetic interleaved sessions cannot cross-accept messages or affect each other's retries; identical credential references on separate keypads resolve independently; rules may deliberately share an action; Lock rules name their keypad/generation. Re-pairing invalidates only that device's mappings. UI shows each keypad's name/MAC and available battery with reading age. Compile ESP32/C3. Two-device physical association/interleaving/reconnect/outage testing needs a second authorized Touch; this does not block local learning/GPIO source work.

## V1-C — Local learning and physical access

Implement the accepted per-keypad UX in UX_FLOWS.md while integrating the existing registry, runtime hardware validation, planner and executor. Keypad status belongs to its own card; dedicated credential pages provide stable eight-second live identification, names and multiple action assignments. Hardware association is a separate page with explicit login loading/error states. The enhanced warning belongs beside fingerprint/action configuration. Learning creates a named disabled reference; explicit enable/rules configure GPIO pulse/state actions. Optional hardware templates follow basic pin editing.

Acceptance: known enabled credential executes its configured isolated relay action; unknown/disabled/invalid input never does. Validate GPIO capability/conflicts/module reservations/polarity; no first-boot activation. Pulses, retriggers, reboot and reused/reset credential mappings behave deterministically. Local processing/relays continue with HA, broker, Wi-Fi, router, internet and web clients absent individually/together. Resolve the native-verification-to-planner assurance adapter explicitly without weakening checks. Actual relay wiring/boot safety evidence required.

## V1-D — Complete appliance and validate V1

In order: adapt BBB MQTT actions → diagnostics/SSE and bounded access history → OTA and browser installer → final ESP32/C3 hardware/outage/power/upgrade validation. HA remains deferred.

Acceptance: broker failure cannot delay GPIO; authenticated bounded console/history omits secrets and reports time/loss honestly; OTA/installer reject incompatible SoC/layout and recover from failed updates; labels/settings work on mobile/desktop; exact hardware/revision and measured limitations documented. No automatic public publication or production installation. Production residual-risk and distribution decisions are separate from the development prototype.

## Credential maintenance follow-up

Plan the useful device-management functions documented by opensb: list supported saved credential metadata, create/delete PIN and NFC entries, and supported fingerprint enrollment/removal. Determine each command's actual device behavior and lifecycle using isolated hardware. Fingerprint enumeration and enhanced-slot relationship retrieval are not proven available through known BLE commands. No extra cloud credential integration. Audit the exact package/source license before reusing any library implementation; otherwise independently implement documented interoperability facts. Never log or include PIN/NFC secrets in ordinary exports. These features follow working local learning/actions, rather than blocking the beta. Enhanced fingerprints may yield two IDs; each can be mapped manually to the same action without a person/group subsystem.

## Current quality follow-through and next acceptance

V1-C and the core V1-D services are integrated in the development prototype: device-scoped naming/assignments, output/action enable/delete and revoke, optional MQTT, persistent paged history, streamed compact access backup/restore and manual OTA. ADR-029 sets explicit target capacity (C3 64/68; ESP32 128/132 credentials/rules), 32 shared actions, selected-size history and two-second original-age admission/submission guards. A private multi-chip installer bundle is generated; no public distribution occurs. Actual software/native/browser evidence is in IMPLEMENTATION_STATUS.md. Optional LED/button runtime assignment and reviewed nonsecret settings restoration are now implemented (ADR-030). Next validate fresh credential recognition → saved mapping → isolated physical relay/MQTT outcomes, disconnection/outage/reboot behavior, two Touch devices and populated configuration/memory loads. C3 baseline configuration/OTA and synthetic maximum-profile decoding do not replace those tests. Persistent history additionally needs interrupted-write/retention/wear evidence; credential reference reuse needs explicit revoke/revalidation. A second Touch and relay wiring/load evidence are scoped hardware needs; they do not justify reintroducing advanced auth/HTTPS or a protocol redesign. Optional physical credential maintenance follows this usable local baseline.

Current UX follow-through (ADR-027): controller-local Remove keypad is available on its individual page; hardware templates are pasted/edited/copied as JSON text and explicitly applied. File-only import/export is superseded. Source-scoped purge and failed-request tests pass; intentional real-device unlink/reassociation and interrupted-write evidence remain part of final hardware validation.

ADR-028 corrects the hardware increment: the implemented template is now a runtime board pin declaration, not a relay/action snapshot. Hardware page separately owns board exposure/reservations and logical output wiring; Actions cannot choose GPIO. The same chip/layout binary supports different runtime profiles. Optional LED/button pin roles are implemented; real board catalog validation and physical role/boot safety evidence remain open.
