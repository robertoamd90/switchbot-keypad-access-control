# Maintainer and contributor workflow

1. Read AGENTS.md and CODEX_START.md. Inspect Git status/identity and authorized milestone. English code/docs; small reviewable changes.
2. Define objective and measurable acceptance criteria. Consult accepted ADRs, security invariants, contracts and blockers; propose an ADR for a significant change, do not silently change architecture.
3. Before external material enters Git, establish exact source SHA/path, ownership/license/dependencies/notices and PROVENANCE.md entry. Unlicensed references remain research-only. Do not copy their tests/assets or translate their implementation.
4. Implement only the scoped increment with bounded resources and explicit ownership. Never couple local authorization to MQTT/network/web/storage availability. No arbitrary pin activation or unsafe cryptographic bypass.
5. Run appropriate meaningful host/build/integration checks; hardware-sensitive claims require actual authorized isolated hardware. Record exact commands/results and NOT RUN limitations. Use clean per-target build outputs, no secrets in command lines or logs.
6. Update specification/contracts/ADRs/provenance/open questions/roadmap as affected. Review staged diff, notices, links and secret redaction. Commit only reviewed source/docs, no generated firmware or confidential fixtures.
7. Open a focused PR describing problem/result, validation and material limitations. Do not merge, publish firmware, change visibility or deploy production systems without the relevant authorization. The maintainer subsequently authorized autonomous incremental implementation and private commits/pushes through completion; retain all open evidence/approval items for final review. No public distribution or production deployment is authorized.

Maintain repository-local `user.name=robertoamd90` and the configured GitHub noreply address. Default branch main. Keep independent history; do not merge upstream reference history. Reference snapshots remain outside the working tree; immutable links belong in docs.

## Review ownership and security

Maintainer reviews scope/architecture and licensing; security-sensitive protocol/admin/update/storage changes also require explicit security review. A contributor cannot self-certify hardware/security based on passing builds. Establish a private vulnerability channel before public launch; current private bootstrap has no published reporting endpoint.

## Release control

No automatic release or Pages deployment workflow during M0. Future CI should use least privilege, pinned dependencies/actions where appropriate and no signing secrets in untrusted PR contexts. Private build artifacts are not public releases. Before any distribution require license/notice/corresponding-source review, accepted security/hardware validation and explicit approval. Signing trust, revocation, support policy and release ownership must be designed before M7 publication.

## Milestone closeout

Each milestone records objective, ADRs, implementation scope, tests, builds, hardware evidence, resource budgets, known limitations and acceptance status. Mark partial work as partial. Preserve older decisions and results rather than rewriting history; add superseding evidence. Dependency upgrades repeat affected checks, not every unrelated test indiscriminately.

Build snapshots are isolated by source identity, partition profile and SoC. The current development profile is 4m-dev-v2; profile transitions must use separate cached sdkconfig/output directories and have explicit OTA compatibility review. No existing v1 layout migration is supported.
