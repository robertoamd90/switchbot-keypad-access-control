# Permanent agent instructions — SKAC

Read this file, then [docs/README.md](docs/README.md) (documentation map) and the documents relevant to the change before editing. English code/docs. Preserve local Git identity `robertoamd90` and its GitHub noreply email. Claude Code loads this file through `CLAUDE.md`.

## Starting a session

1. Inspect worktree, branch and PR state; preserve unrelated changes. PR #10 (advanced auth worker) was closed unmerged on 2026-12-12; its branch `feat/native-auth-worker` is kept as deferred research.
2. Read [implementation status](docs/IMPLEMENTATION_STATUS.md), [roadmap](docs/ROADMAP.md) and [open points](docs/OPEN_QUESTIONS.md) for the current state and next work; [decisions](docs/DECISIONS.md) starts with an index of the ADRs in force.
3. Documents under `docs/history/` are records, not instructions. Status vocabulary: Accepted = maintainer decision; Proposed = unvalidated design; Verified = inspected evidence at a pinned source; Open = unresolved; Blocker = prevents a named task, not all development.

## Current authority and product

The maintainer's Architecture and Scope Correction (ADR-019) supersedes conflicting earlier requirements and ADRs and authorizes incremental implementation, testing, commits, pushes and PRs. Do not resume the obsolete security-first roadmap. KISS, reuse BBB and prioritize a working end-to-end prototype. Do not seek routine implementation approval. Continue independent work around blockers; report genuine missing hardware, permissions/quota or implementation-affecting licensing questions.

SKAC is a practical standalone SwitchBot Keypad Touch controller: native ESP-IDF, no ESPHome/HA dependency, local credential identification/authorization, local automation, direct GPIO relays, optional MQTT, embedded local web configuration, diagnostics/history. Home Assistant is deferred. These accepted choices need a concrete technical blocker and explicit maintainer approval to change.

## Delivery order and reuse

Follow docs/ROADMAP.md for the order of work. No production actuation.

The BBB user experience is a required baseline: navigation, status bar, settings cards, theme controls, Wi-Fi discovery/selection and AP settings must work. Copying its CSS onto a plain form page is insufficient. Do not silently remove accepted V1 features to simplify a prototype. Device association follows the reference fork's guided workflow: account connection → account devices matched to nearby keypads → selection → actual progress/error → credential test. The visible app header and page title use “SwitchBot Keypad Access Control”, not its acronym. Product-facing copy must use SKAC language, without internal BBB comparisons, architecture notes or development rationale; preserve required attribution in source/license/project documentation. Only show account-matched nearby keypad candidates, and enforce membership again in firmware before pairing. Do not require an ownership/model-confirmation checkbox: selecting an eligible account device starts the guided operation. Show the friendly account name prominently, with model/family and MAC visible as secondary information; never require manually typing a MAC for normal setup. Preserve independent implementation: workflow facts may inform SKAC, but unlicensed fork UI/code/assets must not be copied.

BBB is the application infrastructure baseline. Prefer direct GPL-compliant reuse/minimal adaptation of its Wi-Fi/AP, HTTP/UI/auth, MQTT, console/SSE, configuration, OTA and delivery tooling. Consult the exact file inventory in [docs/history/V1_RECOVERY_PLAN.md](docs/history/V1_RECOVERY_PLAN.md) and the pinned [reference analysis](docs/history/REFERENCE_ANALYSIS.md); do not repeat that research. Justify any rewrite against a real incompatibility or requirement; do not build a replacement framework. Retain useful existing SKAC hardware/policy/executor/config code. No additional advanced auth/entropy/storage work without demonstrated V1 need.

## Administration and security

V1 uses local HTTP with BBB-style OPTIONAL authentication, disabled by default, on a trusted LAN/configuration AP. HTTP has no transport confidentiality; Basic credentials, cookies and entered secrets can be intercepted by network attackers. No direct internet exposure or port forwarding. Preserve BBB optional auth: Wi-Fi and configuration must work without setting a username/password. Only explicit user enablement activates login; when enabled, check credentials before protected operations. Changing a password requires matching confirmation in both UI and firmware, with show-password controls and clear errors; disabling auth must work without factory reset. Define recovery without reopening an existing account after storage errors. Apply practical request validation, origin/CSRF protection, bounds and escaped UI text.

HTTPS, per-device certificates/trust installation, custom USB/WebSerial ownership, mandatory encrypted NVS/secure boot/eFuse provisioning are not V1 prerequisites. Existing advanced auth/store/worker components are optional deferred work, not gates to AP/web or interoperability. Never claim physical protection for ordinary NVS. Never log/export passwords, verifiers, keys, tokens, PINs or confidential frames; ordinary exports omit stored secrets.

Implement the manufacturer's existing protocol independently, including supported GCM verification. Do not redesign the wire protocol, weaken checks, accept invalid tags, silently downgrade or claim unavailable guarantees. Separate available verification, intrinsic device limitations, SKAC defects and deployment risks. Previously documented short-tag/nonce limitations are not blockers to isolated interoperability development; do not repeat that research without new evidence. Production risk/deployment decisions remain separate. Unknown/unverified/invalid/ambiguous events never run any action; the only exception is a verified credential without its own entry on a keypad whose Default access is enabled for that credential type (ADR-045). Verified denials of known credentials run only actions the administrator explicitly conditioned on KO or ALWAYS (ADR-041, maintainer decision 2026-12-05); conditions apply to every action kind alike. Protocol code emits normalized events, never drives relays/MQTT directly.

## Hardware and standalone behavior

Chip-specific, board-agnostic, runtime-configurable; one source tree, builds by SoC and necessary memory/layout. ESP32/C3 are initial validation targets, not certified support. No compiled board pin profiles or arbitrary first-boot outputs. Optional LED/button, runtime relay polarity, safe inactive initialization, capability/conflict/module reservations and optional data templates. Preserve existing useful hardware validation. Software cannot guarantee electrical behavior before firmware starts.

After provisioning, credential processing/relay actions must continue with Wi-Fi/router/internet/MQTT/HA/web clients absent. Network, flash and logging must not block local access. Keep bounded work/queues; MQTT is an optional output. No unvalidated firmware on production access systems.

## Licensing, evidence and workflow

Independent implementation with documented provenance, not a formally separated clean room. No copying, mechanical translation or cosmetic restructuring of unlicensed bridge code/tests/assets. A fork does not establish ownership of its full contents. Reuse authorized BBB GPL material with pinned source paths, license/dependency review, preserved notices and provenance in the same change. GPL-3.0-only for SKAC-authored material does not license unresolved third-party rights. Preserve README Project Origins & Acknowledgements verbatim.

Small reviewable increments, explicit ownership and minimal dependencies. Use the configured native agents for narrow nonoverlapping work; no broad dependency upgrades. Documentation-only changes get consistency/link/diff checks, no firmware builds. Implementation gets focused meaningful tests/builds and updated evidence/provenance; distinguish compilation, synthetic tests and physical results. No invented constants or results. Keep docs/OPEN_QUESTIONS.md as the consolidated register and mark superseded ADRs explicitly.

Done means scoped acceptance met with evidence, relevant docs/notices updated and limitations explicit. Keep history/branches/uncommitted work; no destructive Git operations. The repository is public (maintainer decision 2026-12-08), default branch main. New releases, Pages deployments, visibility changes, production deployment and hardware flashing need separate maintainer authorization. The release procedure is in docs/DEVELOPMENT.md.

Authorized SuperMini updates must preserve saved Wi-Fi and other settings. With the verified unchanged layout/active slot, flash the application only; do not erase NVS, overwrite it with defaults, create board backups or change the Mac Wi-Fi/VPN. Earlier blanket wipe permission does not override this later preservation requirement.

Multiple Touch associations must be accounted for before integrating mature rules: scope credentials, sessions, keys and pairing generations per device. Same numeric reference on two keypads is not the same credential. Enhanced fingerprint enrollment may produce two IDs; show the warning beside fingerprint-to-action assignment on the individual keypad page, not in hardware association or generic Activity. Follow docs/UX_FLOWS.md: self-contained keypad cards, dedicated per-keypad credential/action pages, eight-second source-scoped live highlighting, and a separate association page with explicit account-login busy state. Identity grouping is optional, never a prerequisite. Do not add cloud credential/group metadata integration; local mappings suffice. Physical credential management belongs to the SwitchBot app and is excluded from current SKAC scope (ADR-034). Keep the experiment branch as historical evidence.

OTA changes the active application slot. Read `/api/system.running_offset` before any USB application-only maintenance; tests exercised ota_0 (0x40000) and ota_1 (0x210000). Never reuse a hardcoded ota_0 offset or full flash arguments for routine updates. The native V1 access facade and explicit LIMITED_NATIVE policy are documented in ADR-025; keep strict public admission unchanged and do not bypass failed supported verification.

Hardware templates use an editable/copyable JSON text field with explicit Apply and target/pin/conflict validation; do not replace this with a file import/export workflow or claim Tasmota-format compatibility. Keep per-keypad Remove on its dedicated page, with source-scoped local credential/rule/history cleanup, preserved shared actions/outputs/Wi-Fi/other devices, and no physical keypad credential/account deletion. Pairing generations must remain monotonic across removal/reassociation.

Configuration domains (ADR-033, superseding ADR-032 output ownership; Profiles added by ADR-045): Board template = how the board is built. Outputs = what is connected to it. Actions = what those outputs do. Profiles = which actions run, under which conditions and schedule. Keypads = whose credentials use which profile, plus each keypad's optional Default access profile for credentials without their own entry. The editable schema-4 board template JSON (System → Hardware) is the only editor of board properties: name/target, exposed and reserved GPIO, optional integrated LED/button with polarity and board-integrated peripherals. It never contains user outputs, relays, wiring, actions, pulse durations, credentials or rules, and is identical whatever is connected. Outputs `{name,gpio,active_low,enabled}` are installation configuration with their own Outputs page (table plus graphical create/edit/disable/delete via `output`/`delete_output`); GPIO choices respect the template, SoC capability and existing assignments. Outputs have no mode or pulse duration. Main navigation is Keypads, Profiles, Actions, Outputs, History, System; System holds Hardware, Wi-Fi/AP, MQTT, Authentication, Backup, Firmware/OTA and Diagnostics sections. Actions reference output names and support ON/OFF/TOGGLE/PULSE (1–60000 ms per action) or MQTT. Ordered actions may target the same output; PULSE sets ON and restarts its deadline, while ON/OFF/TOGGLE cancel an older pulse timer. Manual Test runs a saved action ID from its Actions row through the executor with the current revision and explicit confirmation (inline two-step Test → Run now, no modal); never run draft actions or real hardware in development/tests. Live status is commanded state, not relay feedback. Preserve unaffected states/deadlines on edits and migrate legacy wiring/durations explicitly; never guess or auto-enable a relay pin/template on an existing controller.

The template is the board exposure/reservation/role authority; do not add a second hardcoded board GPIO blacklist. Native validation checks real SDK input/output capability, actual flash/PSRAM use, active peripheral/console ownership (including `esp_gpio_is_reserved`) and assignment conflicts. Strapping, pad JTAG and UART labels alone do not ban a pin. Show unavailable declared pins with concrete reasons in the selector. The C3 target uses the native USB console: GPIO18/19 remain protected while UART GPIO20/21 are available when otherwise unowned. ROM and an older installed bootloader can still affect pads before application startup; document that electrical limitation without claiming firmware fixes it. Builds remain by chip/layout, never by board.

The generic SuperMini template declares exposure and LED8/button9 active-low and contains no outputs; do not infer relay pins from exposed GPIO. Never automatically apply it or enable new outputs on an existing device. This is configuration data, not hardware evidence, and adds no approval gate or mandatory stop.

Native multi-agent workflow: `.codex/config.toml` selects gpt-6.1-sol/high orchestration, gpt-6-luna/high implementation/exploration/testing and gpt-6.1-sol/xhigh significant independent review. At most three concurrent subagents, no recursive spawning, no overlapping edits, one integration/build owner. Installed CLI 0.172.0 parses the configuration; bundled catalog and actual spawned workers verify the requested models. Project settings govern future sessions; do not claim a hot model switch for an already running orchestrator. Treat every configurable entity as a complete lifecycle: dependencies, modify/disable/delete, persistence, restoration, invalid/resource/concurrent/failure paths, not creation alone. No real access action may be activated without explicit authorization.

## Resource-aware increments (maintainer directive 2026-12-05, permanent)

Lesson from Phase A: never implement a whole feature and discover at final acceptance that resources are insufficient or stable features regressed. Every increment (B2 onward and all later work):

- **Before:** start from an identified, measured, working baseline (tag or commit). Quantify the expected cost in static RAM, heap, stack, flash and transient peaks at full configured capacity with all services active (Wi-Fi, BLE, MQTT, HTTP/TLS, web UI). Count only measured savings as available, never theoretical ones. Assess regression risk on existing features.
- **During:** small, atomic, reversible commits. Measure impact progressively (ELF/map, host `sizeof`, device heap/stack watermarks). Preserve security, determinism and local-path stability. Re-verify pre-existing features, not only new ones. Do not defer integration checks to the end of a phase.
- **After:** compare measurements against the predicted budget and the previous baseline: residual margins, failed allocations, fragmentation (largest free block), stack high-water marks and action reliability under the acceptance profiles. Record evidence, commit and push a working checkpoint, and separate what is verified from what still needs physical or long-duration validation.
- **Stop conditions:** insufficient resources, a regression, excessively reduced margins, or sustainability that cannot be demonstrated. Stop and present alternatives to the maintainer (recover resources, simplify, reduce scope, defer). Never compensate autonomously by architectural compromises, reduced capacities, SDK parameter changes or relaxed acceptance criteria. The roadmap is not an obligation to implement at any cost.
- Keep full autonomy for ordinary implementation decisions within demonstrated resources and consolidated guarantees. Each increment needs explicit maintainer authorization to start; this directive authorizes none.

## Pre-release compatibility (maintainer directive 2026-12-06, ADR-042)

SKAC is not released. Until the first public release, the following carry no backward-compatibility obligation between development builds:
- persisted formats: SKAP, the JSON backup and NVS keys;
- the API.

Do not add any of the following:
- migrations;
- writers for older versions;
- downgrade mechanisms;
- UI for older configurations;
- code ahead of the feature that uses it;
- test campaigns dedicated to pre-release compatibility.

Introduce new persistent fields in the increment whose feature enforces them. Write and read one format version; anything else fails closed.

When a format changes, reconfigure the bench boards or restore a compatible backup. Overwriting or erasing stored data still needs explicit maintainer authorization.

Security, data integrity, rejection of unsupported configurations, determinism and resource sustainability are unchanged. Backward compatibility becomes a requirement from the first public release.

## CI policy (maintainer directive 2026-12-12, supersedes the 2026-12-05 resource policy)

The repository is public: standard GitHub-hosted runners cost no Actions minutes. The 2026-12-05 minute limit applied while the repository was private.

- `validate.yml` runs on every pull request push and on pushes to `main`, plus `workflow_dispatch` (`scope=core|full`). Documentation-only changes do not trigger it; installer packaging inputs (`LICENSE_POLICY.md`, `THIRD_PARTY_NOTICES.md`, `docs/distribution/`) do. Merges no longer need `[skip ci]`.
- Pull requests and `main` run the full matrix and upload sealed candidates and the qualification installer as 7-day artifacts. Release images come from `installer-qualification-<commit>` of the tagged commit (docs/DEVELOPMENT.md).
- During intense development prefer `scripts/local-ci.sh core|full` on the Mac: it gives a faster answer than waiting for GitHub. GitHub CI remains the verification of record for pull requests, `main` and releases.
- Releases follow the procedure in docs/DEVELOPMENT.md with `scripts/release.py`: images only from the CI artifact of the tagged `main` commit, never from a local build.
- Never dispatch for documentation-only changes. Never start duplicate runs; cancel a superseded run (`gh run cancel`). Do not change these triggers without maintainer approval.
