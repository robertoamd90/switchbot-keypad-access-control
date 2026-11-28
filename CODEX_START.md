# Agent entry point

1. Read AGENTS.md and docs/V1_RECOVERY_PLAN.md. The maintainer's scope correction and subsequent continuation authorization supersede the old security-first roadmap and stop-after-review instruction.
2. Inspect worktree/branch/PR state; preserve unrelated changes and local robertoamd90/noreply identity. PR #10 is deferred pending a demonstrated V1 need, not the default next merge.
3. Read current PROJECT_SPEC.md, ARCHITECTURE.md, ROADMAP.md and ADR-019 in DECISIONS.md. Use IMPLEMENTATION_STATUS.md and ROADMAP.md for the current increment; V1_RECOVERY_PLAN.md preserves the historical recovery/reuse decisions, not an instruction to repeat completed AP/web work.
4. Before reuse consult PROVENANCE.md, pinned REFERENCE_ANALYSIS.md and the BBB file inventory. No unlicensed bridge code/tests/assets; no repeat Phase 0 research.
5. Follow SECURITY.md and OPEN_QUESTIONS.md. V1 is local HTTP with optional, default-off authentication; TLS/certificates/custom USB ownership/eFuse/encrypted-store prerequisites are superseded. Preserve supported protocol checks and hardware independence.
6. Multi-keypad support is an early V1 requirement (ADR-024), before learning/rule integration. Preserve per-device identity/key/generation/session isolation. Enhanced IDs can manually share actions; grouping is optional and extra cloud credential metadata is excluded.
7. Preserve the actual BBB UX baseline and guided account/device/progress workflow. Names, model/family and MAC are visible; Wi-Fi must be searchable/selectable. No silent V1 descope.
8. Implement small BBB-based increments with focused evidence. No builds for documentation-only edits. Continue independent tasks around genuine blockers; report missing hardware/rights/quota honestly. No public release, production deployment or unauthorized flashing.

Status vocabulary: Accepted = maintainer decision; Proposed = unvalidated design; Verified = inspected evidence at a pinned source; Open = unresolved; Blocker = prevents a named task, not all development. IMPLEMENTATION_STATUS.md preserves actual historical results. Documents marked historical/deferred do not impose V1 requirements.
