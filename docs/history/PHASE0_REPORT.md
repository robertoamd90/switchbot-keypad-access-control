# Phase 0 report — 2026-11-27

> Historical Phase 0 report. Later implementation evidence is in IMPLEMENTATION_STATUS.md; current scope is ADR-019/V1_RECOVERY_PLAN.md. Earlier security prerequisites and milestone ordering are not current instructions.

## Delivery and repository

- Repository: [robertoamd90/switchbot-keypad-access-control](https://github.com/robertoamd90/switchbot-keypad-access-control).
- Visibility: **private**; independent repository (`fork=false`); default branch **main**. GitHub account verified as `robertoamd90`, ID 61760575, before creation. Target did not exist at preflight.
- Initial documentation commit: [`1892208b8668c15fd8df28926571b0fe6dc08b30`](https://github.com/robertoamd90/switchbot-keypad-access-control/commit/1892208b8668c15fd8df28926571b0fe6dc08b30), pushed and remotely verified. It is a root commit with no parents; no inherited reference history.
- Commit identity: `robertoamd90 <61760575+robertoamd90@users.noreply.github.com>`; global identity unchanged.
- This report and its README index entry are a follow-up documentation commit; its exact SHA is available in Git history and the session delivery report. No self-referential commit hash is embedded here.
- No firmware, protocol implementation, public release, Pages deployment or production hardware operation was performed. Implementation milestones remain unstarted.

## Documents created

Root: README.md, AGENTS.md, CODEX_START.md, .gitignore, LICENSE and LICENSE_POLICY.md.

Required documents: PROJECT_SPEC.md, ARCHITECTURE.md, DECISIONS.md, PROVENANCE.md, SECURITY.md, HARDWARE.md, PROTOCOL_RESEARCH.md, API_CONTRACTS.md, ROADMAP.md, VALIDATION.md, WORKFLOW.md and OPEN_QUESTIONS.md under docs/.

Additional deliverables: [REFERENCE_ANALYSIS.md](REFERENCE_ANALYSIS.md) with pinned evidence and inventory; this report. README contains the complete mandatory acknowledgement. Eight ADRs record accepted direction and provisional implementation choices with context, alternatives, decision, rationale, evidence and consequences.

## Reference commit pins

| Repository / branch | Exact commit |
| --- | --- |
| robertoamd90/blu-button-bridge main | `bf5822b2f4822e2722da7d9a2818482e5dfdd87b` |
| pierluigizagaria/switchbot-keypad-bridge main | `87471f2c986f09b6415f472be1ee4be6d68117cf` |
| robertoamd90/switchbot-keypad-bridge main | `87471f2c986f09b6415f472be1ee4be6d68117cf` |
| fork feat/keypad-gcm | `87470f81156fb85c347efa10d7f79adde7ea5ffd` |
| fork feat/keypad-gcm-experimental | `85b97a4234d0bc01f40601e71da5e1af88829a53` |
| fork feat/keypad-gcm-investigation | `ec071cbc90956984e797eee9af53ed53a77469fc` |

Immutable source links, path-level findings and compare metadata are in REFERENCE_ANALYSIS.md. No branch was selected as production authority.

## Verified findings and proposed reuse

Verified by static inspection: BBB uses native ESP-IDF with locked IDF 6.0.0, MQTT 1.0.0 and cJSON 1.7.19~2; broad manifest minimums are not tested support ranges. Its C3 NimBLE profile enables central/observer and disables peripheral/broadcaster. Board profiles hard-code pin/polarity allowlists and feed build/installer/OTA asset identities. Dual OTA slots do not establish rollback; C3 rollback is disabled in the inspected config. Only a Pages workflow was found, not an existing multi-target build/test CI suite.

Candidate reuse after per-file/transitive rights review: bounded diagnostic console, selected Wi-Fi/AP lifecycle, MQTT output/configuration, embedded UI/REST patterns, OTA job/integrity logic, packaging and browser-install concepts. Redesign mandatory authentication/secret export, generic hardware manager, safe config recovery and local access scheduling. Do not import Shelly BLE policy or compile-time board model. In particular, BBB's optional auth, unsalted SHA-256 verifier/backup and NVS erase fallback must not become SKAC defaults.

The focused GCM branch has actual short-tag verification, session/slot ownership, cached duplicates and bounded completion. Experimental is mainly a task specification; investigation is a larger diagnostic/research line. GCM host session tests use crypto doubles, and upstream hardware reports are not SKAC results.

## Recommended baseline and architecture

**Proposed M1 baseline:** ESP-IDF v6.0 at `662a3be354759d9487bf4b1a629fadb766cb1800`, because of BBB's actual lock/config evidence. Check current supported patch/security status before freeze. **Fallback candidate:** v5.5 at `8c750b088c7cd857d079c0eeb495da199b359461`. Neither has been compiled for SKAC. NimBLE role coexistence, memory and actual crypto API suitability must be demonstrated on ESP32/C3.

Proposed structure: platform hardware/config/connectivity/MQTT/diagnostics/OTA; separated BLE transport, provisioning and independent protocol/security; local credential/rule core and single action scheduler with GPIO/MQTT providers; bounded access history; authenticated admin REST/UI/SSE. Small modules may share an ESP-IDF component initially. Protocol code cannot actuate outputs. MQTT/history/logging use asynchronous bounded queues, outside the local decision path.

Hardware strategy: binaries by SoC/flash/layout/security profile, optional data templates and runtime validated pins/polarities/modes. No arbitrary first-boot outputs, optional LED/button, explicit module/peripheral reservations and no automatic unsafe GPIO migration. External relay bias and actual boot/power measurements are required; no hardware compatibility is claimed. Numeric resource/deadline proposals remain hypotheses in API_CONTRACTS.md.

## Security and provenance

**Production blocker:** inspected GCM code checks only a 16-bit tag prefix and uses the same key/nonce for request and reply. This does not provide standard full-tag/unique-nonce GCM guarantees; CTR is not an authenticated fallback. Session bounds and duplicate suppression do not establish complete authenticity or replay protection. Adequate compatible protections need evidence and security review; otherwise no production access-control release.

Threat model covers radio/network attackers, pairing/session/key lifecycle, credential slot reuse, mandatory admin authorization, malformed input/exhaustion, storage/reset, signed updates, physical tamper and power/relay safety. Passwords/tokens/keys/PINs/sensitive credential data/confidential raw frames must never reach ordinary logs or exports. Secret storage, admin transport/bootstrap and signed-update trust remain design gates, with target-specific hardening profiles to review.

A and A2 still have no detected explicit software license, including inspected GCM branch trees. No unlicensed implementation/tests/assets were incorporated. BBB has GPL v3 text/README; future selected files/dependencies need notice/license audit. SKAC-authored material is GPL-3.0-only, without purporting to license unresolved third-party rights. Only the standard GPL text was reproduced verbatim from BBB's LICENSE with its notice. Approach is independent implementation with documented provenance, not formal clean room. Maintainer ownership of separable contributions and permission for reuse remain unresolved.

## Measured execution and checks

Actual Phase 0 checks passed:

- Required initial files exist; local Markdown links resolve in the initial documentation set.
- Full mandatory README acknowledgement matches the supplied text.
- LICENSE bytes match the pinned BBB standard GPL text.
- Six reference inventory pins are full 40-character SHAs; provenance/BBB pin cross-check passed.
- Inspected A2 main/all three candidate branch trees: no LICENSE/COPYING/NOTICE path detected.
- Tracked inventory consists of documentation, license and ignore policy only; basic private-key/GitHub-token/AWS-key pattern review found no matches. This is a limited check, not a complete secret-scanner certification.
- Ignore checks cover .env, secrets directory, private captures, pcapng, build outputs and key files.
- Staged whitespace check (`git diff --cached --check`) passed before initial commit.
- Initial push succeeded; GitHub reports the expected author, noreply email and root SHA. Repository metadata confirms private/main/independent and zero releases at inspection.

The final follow-up commit is subject to the same local link/whitespace/content checks and remote SHA/visibility verification in the delivery session. Firmware compilation, host firmware tests, reference test execution, actual AES backend validation, keypad pairing and all physical/security/outage/OTA tests: **NOT RUN**. No firmware exists to validate. No source/test reuse occurred.

## Open decisions and next work

Before M1, maintainer review/authorization is needed for the proposed implementation PR, baseline/patch-validation plan, exact BBB file imports/notices and ownership/authenticated admin transport design before exposure. The accepted native/local/board-agnostic decisions do not need reconsideration absent a concrete blocker.

Before M3, confirm authoritative branch/captures, exact authorized Touch hardware/firmware, evidence retention and any contributor reuse rights. Review independent protocol design and the unresolved security basis; approval does not replace evidence of adequate security. Other questions: credential slot lifecycle, cloud/account provisioning, flash/layout/RAM bounds, module reservations/relay circuit, history wear/retention, update trust/recovery and private vulnerability reporting. Full owner/gate register: OPEN_QUESTIONS.md.

Recommended order: M1 foundation → M2 hardware → accepted M3 interoperability → M4 credentials → M5 automation → M6 complete UI/history → M7 packaging/OTA → M8 final hardware/security readiness → M9 optional HA. Authorized protocol observation can run alongside foundation work; synthetic M4/M5 work can precede M3 acceptance but must not connect real keypad events to physical access without the M3 gate. UI, packaging design and security validation evolve incrementally.

Proposed first implementation PR: **M1: establish reproducible ESP-IDF foundation and safe configuration boundaries**. Minimal composition root, no assigned outputs, SoC build profiles, reviewed SDK/dependency pins, versioned configuration validation with meaningful host tests, redacted diagnostics and private CI. No SwitchBot protocol, relay engine, release publishing or full UI in that first PR. Detailed acceptance criteria and milestone dependencies: ROADMAP.md. No implementation PR was created in Phase 0.
