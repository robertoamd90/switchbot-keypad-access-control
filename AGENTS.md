# Permanent agent instructions — SKAC

Read this file, CODEX_START.md, docs/V1_RECOVERY_PLAN.md and the documents relevant to the change before editing. English code/docs. Preserve local Git identity `robertoamd90` and its GitHub noreply email.

## Current authority and product

The maintainer's Architecture and Scope Correction supersedes conflicting earlier requirements and ADRs. The subsequent continuation instruction authorizes incremental implementation, testing, private commits/pushes and PRs after this documentation recovery; the earlier stop-after-review instruction is superseded. Do not resume the obsolete security-first roadmap. KISS, reuse BBB and prioritize a working end-to-end prototype. Do not seek routine implementation approval. Continue independent work around blockers; report genuine missing hardware, permissions/quota or implementation-affecting licensing questions.

SKAC is a practical standalone SwitchBot Keypad Touch controller: native ESP-IDF, no ESPHome/HA dependency, local credential identification/authorization, local automation, direct GPIO relays, optional MQTT, embedded local web configuration, diagnostics/history. Home Assistant is deferred. These accepted choices need a concrete technical blocker and explicit maintainer approval to change.

## Delivery order and reuse

Follow docs/ROADMAP.md: Wi-Fi/configuration AP → basic BBB-derived web UI → Touch association/events → learning → runtime GPIO/rules/relays → MQTT → diagnostics/history → OTA/browser installer → final validation. Demonstrate method/reference display on authorized isolated hardware before expanding the foundation. Use diagnostic sinks first; no production actuation.

The BBB user experience is a required baseline: navigation, status bar, settings cards, theme controls, Wi-Fi discovery/selection and AP settings must work. Copying its CSS onto a plain form page is insufficient. Do not silently remove accepted V1 features to simplify a prototype. Device association follows the reference fork's guided workflow: account connection → account devices matched to nearby keypads → selection → actual progress/error → credential test. The visible app header and page title use “SwitchBot Keypad Access Control”, not its acronym. Product-facing copy must use SKAC language, without internal BBB comparisons, architecture notes or development rationale; preserve required attribution in source/license/project documentation. Only show account-matched nearby keypad candidates, and enforce membership again in firmware before pairing. Do not require an ownership/model-confirmation checkbox: selecting an eligible account device starts the guided operation. Show the friendly account name prominently, with model/family and MAC visible as secondary information; never require manually typing a MAC for normal setup. Preserve independent implementation: workflow facts may inform SKAC, but unlicensed fork UI/code/assets must not be copied.

BBB is the application infrastructure baseline. Prefer direct GPL-compliant reuse/minimal adaptation of its Wi-Fi/AP, HTTP/UI/auth, MQTT, console/SSE, configuration, OTA and delivery tooling. Consult the exact file inventory in V1_RECOVERY_PLAN.md. Justify any rewrite against a real incompatibility or requirement; do not build a replacement framework. Retain useful existing SKAC hardware/policy/executor/config code. No additional advanced auth/entropy/storage work without demonstrated V1 need.

## Administration and security

V1 uses local HTTP with BBB-style OPTIONAL authentication, disabled by default, on a trusted LAN/configuration AP. HTTP has no transport confidentiality; Basic credentials, cookies and entered secrets can be intercepted by network attackers. No direct internet exposure or port forwarding. Preserve BBB optional auth: Wi-Fi and configuration must work without setting a username/password. Only explicit user enablement activates login; when enabled, check credentials before protected operations. Changing a password requires matching confirmation in both UI and firmware, with show-password controls and clear errors; disabling auth must work without factory reset. Define recovery without reopening an existing account after storage errors. Apply practical request validation, origin/CSRF protection, bounds and escaped UI text.

HTTPS, per-device certificates/trust installation, custom USB/WebSerial ownership, mandatory encrypted NVS/secure boot/eFuse provisioning are not V1 prerequisites. Existing advanced auth/store/worker components are optional deferred work, not gates to AP/web or interoperability. Never claim physical protection for ordinary NVS. Never log/export passwords, verifiers, keys, tokens, PINs or confidential frames; ordinary exports omit stored secrets.

Implement the manufacturer's existing protocol independently, including supported GCM verification. Do not redesign the wire protocol, weaken checks, accept invalid tags, silently downgrade or claim unavailable guarantees. Separate available verification, intrinsic device limitations, SKAC defects and deployment risks. Previously documented short-tag/nonce limitations are not blockers to isolated interoperability development; do not repeat that research without new evidence. Production risk/deployment decisions remain separate. Unknown/invalid/ambiguous events cannot authorize physical actions. Protocol code emits normalized events, never drives relays/MQTT directly.

## Hardware and standalone behavior

Chip-specific, board-agnostic, runtime-configurable; one source tree, builds by SoC and necessary memory/layout. ESP32/C3 are initial validation targets, not certified support. No compiled board pin profiles or arbitrary first-boot outputs. Optional LED/button, runtime relay polarity, safe inactive initialization, capability/conflict/module reservations and optional data templates. Preserve existing useful hardware validation. Software cannot guarantee electrical behavior before firmware starts.

After provisioning, credential processing/relay actions must continue with Wi-Fi/router/internet/MQTT/HA/web clients absent. Network, flash and logging must not block local access. Keep bounded work/queues; MQTT is an optional output. No unvalidated firmware on production access systems.

## Licensing, evidence and workflow

Independent implementation with documented provenance, not a formally separated clean room. No copying, mechanical translation or cosmetic restructuring of unlicensed bridge code/tests/assets. A fork does not establish ownership of its full contents. Reuse authorized BBB GPL material with pinned source paths, license/dependency review, preserved notices and provenance in the same change. GPL-3.0-only for SKAC-authored material does not license unresolved third-party rights. Preserve README Project Origins & Acknowledgements verbatim.

Small reviewable increments, explicit ownership and minimal dependencies. No routine subagents or broad dependency upgrades. Documentation-only changes get consistency/link/diff checks, no firmware builds. Implementation gets focused meaningful tests/builds and updated evidence/provenance; distinguish compilation, synthetic tests and physical results. No invented constants or results. Keep docs/OPEN_QUESTIONS.md as the consolidated register and mark superseded ADRs explicitly.

Done means scoped acceptance met with evidence, relevant docs/notices updated and limitations explicit. Keep history/branches/uncommitted work; no destructive Git operations. Repository stays private, default main. No public visibility change, releases, Pages publication, production deployment or hardware flashing without separate authorization.

Authorized SuperMini updates must preserve saved Wi-Fi and other settings. With the verified unchanged layout/active slot, flash the application only; do not erase NVS, overwrite it with defaults, create board backups or change the Mac Wi-Fi/VPN. Earlier blanket wipe permission does not override this later preservation requirement.
