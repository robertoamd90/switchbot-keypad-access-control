# Development workflow — revised V1

Read AGENTS.md, CODEX_START.md and V1_RECOVERY_PLAN.md. Current requirements are ADR-019, not the archived roadmap or deferred security designs. Incremental implementation/testing/private commits/pushes/PRs are authorized after documentation recovery. No routine approval requests; continue independent work when hardware, rights or permissions block a scoped task. The earlier stop-after-review instruction is superseded.

1. Inspect worktree/branch/PR state and preserve unrelated work. Keep local robertoamd90/noreply identity. Use a V1 branch from main; do not accidentally merge PR #10 with documentation or AP/web work.
2. Pick the next small product increment from ROADMAP.md. Prefer direct BBB reuse/minimal adaptation; justify rewrites by concrete incompatibility. Audit only files/dependencies/assets actually imported, preserve GPL notices and provenance. No unlicensed bridge code/tests/assets.
3. Implement AP/web first, protocol diagnostics next, then existing local access components. No advanced auth/TLS/USB/security provisioning framework without demonstrated V1 need. Preserve available verification and runtime hardware portability.
4. Run meaningful focused tests/builds for code. Documentation-only review uses link/diff/consistency checks, no firmware build. Physical claims require named authorized hardware; record NOT RUN rather than simulated success. Avoid routine subagents, broad upgrades, unrelated regeneration and repeated intrinsic protocol research.
5. Update actual evidence, current contracts/provenance and OPEN_QUESTIONS.md. Small reviewable private commits/PRs; merge only relevant validated work. Preserve history/branches; no destructive operations or indiscriminate reset/erase.

Repository stays private/main. No public releases/Pages/visibility changes, production deployment or unauthorized flashing. Local HTTP requires trusted LAN/AP, configured authentication and honest confidentiality/physical-storage limitations. Network failures must not block local access. Ordinary exports/logs never include stored secrets.

SDK remains pinned in config/toolchain.json. Build snapshots remain isolated by source identity/profile/SoC; 4m-dev-v2 exists, no old-layout OTA migration is assumed. Do not change dependencies/layout merely to simplify paperwork. The old autonomous goal was paused at maintainer request; subsequent work follows the corrected authorized scope, never obsolete priorities.
