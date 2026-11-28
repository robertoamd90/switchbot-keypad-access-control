# Revised V1 roadmap

ADR-019 supersedes the prior M0–M9 execution order. Existing completed code/tests remain useful evidence; no Phase 0 restart. Historical roadmap: history/PRE_V1_ROADMAP.md. Incremental implementation/testing/private commits/pushes/PRs are authorized after documentation recovery. Public releases/visibility changes/production deployment remain unauthorized. PR #10 is held as deferred optional work.

## V1-A — Configuration AP and usable local web

Adapt BBB Wi-Fi/AP/NVS helpers, HTTP server, embedded Wi-Fi/setup page and authentication. Keep outputs disabled and remove unrelated BBB device/board routes. Ordinary NVS and local HTTP are supported; no TLS/USB/eFuse prerequisites.

Acceptance includes the actual BBB usability baseline (ADR-023): organized status/navigation/cards/theme, Wi-Fi discovery/tap-to-select/rescan, AP settings/control and clear error/recovery behavior. A flat manual-SSID form is insufficient. ESP32/C3 compile; on named authorized lab hardware boot exposes configuration AP, page loads on mobile/desktop, admin setup and Wi-Fi save/reconnect work across reboot, failed STA credentials retain/recover configuration access. Default-off authentication permits configuration without credentials; when explicitly enabled, invalid/missing credentials deny. Password confirmation mismatch must not save; enable/login/reboot/disable/reboot must work without a factory reset. No stored secret echo/export; no arbitrary GPIO. Local AP operation requires no internet. C3 AP/web boot and optional-auth enable/login/two-reboot/disable results are obtained; external STA save/recovery/outage results remain pending.

## V1-B — Earliest useful Touch prototype

Independently implement association, BLE lifecycle and supported GCM verification from existing fork research; use diagnostic sinks. Display supported credential method/reference in the local UI, enforcing authentication when enabled. No relay authorization required to prove this milestone.

Acceptance: authorized named Touch model/firmware associates, at least one actually available credential method/reference is repeatedly displayed, failed verification/malformed messages produce no eligible access action, disconnect/reconnect works, and Wi-Fi/AP failure does not disable local event receipt. Record observed vs inferred fields and protocol limitations. Extend PIN/fingerprint/NFC/Lock only with evidence, no invented values. Branch authority and hardware/captures are scoped evidence needs, not a requirement to fix the manufacturer's protocol.

## V1-C — Local learning and physical access

Integrate existing registry, runtime hardware validation, planner and executor. Learning creates a named disabled reference; explicit enable/rules configure GPIO pulse/state actions. Optional hardware templates follow basic pin editing.

Acceptance: known enabled credential executes its configured isolated relay action; unknown/disabled/invalid input never does. Validate GPIO capability/conflicts/module reservations/polarity; no first-boot activation. Pulses, retriggers, reboot and reused/reset credential mappings behave deterministically. Local processing/relays continue with HA, broker, Wi-Fi, router, internet and web clients absent individually/together. Resolve the native-verification-to-planner assurance adapter explicitly without weakening checks. Actual relay wiring/boot safety evidence required.

## V1-D — Complete appliance and validate V1

In order: adapt BBB MQTT actions → diagnostics/SSE and bounded access history → OTA and browser installer → final ESP32/C3 hardware/outage/power/upgrade validation. HA remains deferred.

Acceptance: broker failure cannot delay GPIO; authenticated bounded console/history omits secrets and reports time/loss honestly; OTA/installer reject incompatible SoC/layout and recover from failed updates; labels/settings work on mobile/desktop; exact hardware/revision and measured limitations documented. No automatic public publication or production installation. Production residual-risk and distribution decisions are separate from the development prototype.

## Exact next increment

V1-A BBB AP/web now includes the restored functional UI baseline and actual native Wi-Fi scan proof; V1-B independent diagnostic/provisioning code now compiles with synthetic/native validation. Next: use a named authorized physical Keypad Touch and local UI account entry to validate scan → association → repeated supported method/raw-reference display, then reconnect and Wi-Fi-loss behavior. Do not ask for passwords in chat or change the Mac network. Missing Touch/account evidence blocks that physical acceptance, not source work. Once diagnostic proof is recorded, integrate existing learning/registry and runtime GPIO/rules/executor as V1-C; do not revive PR #10 or mandatory HTTPS/USB ownership.
