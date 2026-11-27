# Historical pre-correction document — superseded

Not current instructions. See ../V1_RECOVERY_PLAN.md and the current document with this name. Relative links below retain their original historical context.

# Implementation roadmap

Phase 0 delivered research and documentation only. The maintainer subsequently authorized autonomous incremental implementation through completion. M1 is in progress; no firmware milestone is fully accepted yet. See IMPLEMENTATION_STATUS.md. Acceptance evidence must distinguish actual results from planned checks. Milestones are incremental review scopes. Implementation and private commits/pushes are authorized; publication/production use and evidence-dependent gates remain separate.

## Dependency order

M0 → M1 → M2. M3 evidence gathering can proceed alongside M1/M2 within the subsequently authorized development scope, but physical authorization integration is gated by security adequacy. M4/M5 may develop against synthetic events after M1/M2 without claiming protocol support; M3 acceptance is required before connecting real keypad events to access actions. M6 UI evolves during M1–M5, completed after M4/M5. M7 packaging design starts in M1; release-ready packaging depends on M6 and validated layout. M8 is a cross-cutting validation discipline with final sign-off after M3–M7. M9 follows accepted standalone core; HA never blocks it.

## M0 — Research and Architecture

Deliver independent private main repository, required English documents, mandatory acknowledgement, permanent agent instructions, GPL policy, pinned references/dependency/reuse inventory, board analysis, preliminary threat model, provisional contracts, ADRs, acceptance criteria and blockers. Acceptance: all required documents present, local links resolved, reference SHAs/branch divergence recorded, no imported unlicensed material/secrets/generated firmware, bootstrap commit pushed and remote identity/visibility/default branch verified. Unresolved research gates are explicit, not disguised as completed security analysis.

## M1 — Platform Foundation

Objective: reproducible minimal native platform with safe configuration, diagnostics, connectivity and protected basic administration; no production SwitchBot parser or physical access action.

- Pin SDK/toolchain and managed dependencies; build ESP32 and C3 from clean directories using minimal target defaults. Record commands, sizes, dependency notices and actual results.
- Prove NimBLE peripheral/GATT advertising and optional provisioning central-role feasibility with a synthetic isolated service, Wi-Fi coexistence and measured heap/task margins; not a protocol compatibility claim.
- Implement versioned config candidate validation, recoverable persistence, secret-store boundary and redacted diagnostics; test corruption/unknown version/interrupted update recovery with zero enabled outputs.
- Implement Wi-Fi/AP lifecycle and basic status/admin server only with reviewed ownership/authentication/transport defaults. Verify unauthenticated mutation is denied and no stored secrets/verifiers are returned. If transport/bootstrap design is unresolved, keep admin functionality disabled rather than expose an insecure interim service.
- Add CI build/host checks with read-only permissions, no releases/deployment, isolated outputs and pinned tool dependencies.

Exit: both target builds pass, targeted host tests pass, named lab smoke-test evidence exists for BLE roles/coexistence or the blocker is explicit; baseline ADR finalized, no arbitrary pins initialized. Implementation scope is now authorized. Resolve routine baseline/import choices with documented evidence and record final-review items; ownership/transport security must be established before exposing administration.

## M2 — Universal Hardware

Objective: runtime validated optional LED/button and named outputs, no board-specific firmware variants.

Acceptance: host tests cover conflicting, input-only, memory-reserved, strap, USB/JTAG/console and incompatible template assignments; generic first boot enables zero arbitrary outputs; rejected/partial restore and migration cannot energize pins. Import/export/schema round trips preserve compatible data and reject wrong target/version. On named ESP32/C3 test assemblies, scope-record startup/reset/brownout/invalid-config states using dummy loads; document module reservations, external bias and a demonstrated no-button recovery path. No broad board compatibility claim.

## M3 — SwitchBot Interoperability

Objective: independently implemented Touch transport/provisioning/protocol/security with normalized event delivery to a dummy sink.

Entry: approved authorized hardware/capture plan, maintainer-confirmed branch/evidence authority, rights boundaries and reviewed protocol/security design. Do not copy reference code/tests. Production access release remains blocked by unresolved short-tag/nonce-reuse/authentication issues.

Acceptance: exact model/firmware and provisioning prerequisites recorded; independent PIN/fingerprint/NFC/Lock interpretation, battery only if verified; positive/negative parser and actual crypto known-answer tests; mutation/wrong-key/tag/slot/session, duplicates/reorder/reconnect/reboot and resource limits tested with zero dummy access authorizations for rejected events. Demonstrate key/nonce/freshness semantics and adequate compatible authenticity, integrity and replay protections; no downgrade or decrypt-only path. Report real device observations separately from synthetic fixtures. If security adequacy fails, mark M3 production gate blocked and retain research-only status; no relay connection on that basis.

## M4 — Credential Management

Objective: normalized references, optional identity grouping and authorized learning.

Acceptance: same numeric device ref on different keypad/method/generation never resolves as the same credential; reset/delete/re-enroll tests invalidate stale identity; confirmed stable/unstable slot behavior documented. Admin-only time-limited learning creates disabled refs without rules/actions, with explicit confirmation/cancel/timeout. Unknown/disabled/ambiguous refs deny. Persistence/migration tests pass; real references require accepted M3 evidence, synthetic work may precede it.

## M5 — Local Automation

Objective: deterministic default-deny rules, pulse/state outputs and optional MQTT publish.

Acceptance: ordering, same-output conflicts, retrigger, pulse deadlines/jitter, queue-full admission, stale config cancellation and partial failures match reviewed contracts. Invalid/unknown/replayed/unauthenticated events cause zero output writes. Prove GPIO succeeds without broker/network/HA/web, including combined outages; MQTT backlog never delays local actions. Measure defined local deadline and end-to-end keypad/session latency on both targets under specified load (provisional 100 ms scheduler-path target in API_CONTRACTS.md must be confirmed or revised with evidence). No unbounded locks/waits. Power loss never replays pending actions.

## M6 — Web Interface and History

Objective: full desktop/mobile standalone appliance journey, no YAML/compilation required.

Acceptance: authenticated dashboard, keypad, credentials/learning, rules/actions, hardware, Wi-Fi, MQTT, history and system workflows tested; invalid config errors actionable; no secret echo/export; malicious labels escaped, CSRF/origin/session boundaries tested. Bounded SSE clients cannot stall core. Retention/count/time-quality/drop markers demonstrable; persistent history only after explicit wear budget and power-loss review. Reset/restore scopes and recovery work without optional LED/button.

## M7 — Release Infrastructure

Objective: multi-SoC/memory/layout packaging, private validation artifacts and planned browser installer/OTA.

Acceptance: reproducible artifact identity and manifest compatibility; full/OTA image offsets/sizes/hash metadata checked; wrong SoC/layout/security/config schema rejected; interrupted upload/download, signature failure, rollback and boot validation tested. Installer clearly states erase/recovery prerequisites and tested targets. Signed-update trust/key management reviewed; no public deployment/release without separate approval. Packaging work itself does not authorize publication.

## M8 — Hardware Validation and Security Review

Objective: production readiness assessment, not automatic production approval.

Acceptance: named hardware matrix for ESP32/C3, measured GPIO startup safety, all standalone outage cases, power cuts during config/provisioning/OTA, low-memory/overload and sustained RF/network churn; proposed soak minimum 72 hours per initial target with no unauthorized actuation/watchdog reset and recorded heap/latency drift. Security review covers protocol, admin, secret storage, reset, update chain and physical profiles; all release blockers resolved or scope explicitly excludes unsupported claims. Licensing/provenance and corresponding-source review complete. Document residual risks and recovery. Maintainer separately approves any public release/visibility change or production deployment.

## M9 — Optional Home Assistant Integration

Acceptance: MQTT Discovery/availability, battery if supported, diagnostic/last-event entities and optional notifications; no remote identity/authorization dependency. Broker and HA outages cause no local regression. Privacy-aware publishing and observer-only scope are explicit; repeat standalone tests after integration.

## Proposed first implementation PR

Title: `M1: establish reproducible ESP-IDF foundation and safe configuration boundaries`.

Keep the first PR small: minimal main/composition root with no GPIO assignments, reviewed v6.0 SDK pin and ESP32/C3 build profiles by SoC, dependency/provenance inventory, versioned configuration validation skeleton with actual meaningful host tests, redacted boot diagnostics and private build CI. Do not bundle the protocol, relays, installer or complete UI. Include a reproducible follow-up BLE-role/coexistence experiment plan; basic networking/protected admin can follow in the next M1 PR after its ADR review. Exit evidence: clean multi-target compilation, invalid/unsupported config tests, no output setup, no secrets/imports outside audited scope, updated ADR/resource baseline and explicit remaining M1 work. The foundation scope is now being implemented; current results and remaining M1 work are tracked in IMPLEMENTATION_STATUS.md.

M1 progress: protected-owner storage boundary/native adapter now exists (ADR-016). This does not close the milestone: secure key/initial ownership provisioning, TLS trust, remaining secret schemas, native worker/entropy and networking remain pending. Track these in OPEN_QUESTIONS.md and PROTECTED_STORAGE.md.

M1 progress: static single-slot authentication worker/native boot composition now exists (AUTH_WORKER.md/ADR-018). It starts blocked without jobs or a live owner. Actual native entropy/owner/HTTPS integration and measured scheduling/crypto contention remain milestone work, with no network functionality enabled by this change.
