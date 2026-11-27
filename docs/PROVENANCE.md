# Provenance inventory

Method: **independent implementation with documented provenance**. The same development agent inspected references; this is not a formally separated clean-room process. Attribution, new architecture and rewriting are not legal guarantees.

Full immutable source links and branch metadata are in [REFERENCE_ANALYSIS.md](REFERENCE_ANALYSIS.md). Inspection date: 2026-11-27. Maintain this inventory in the same PR as any incorporation.

| ID | Material / exact source | Use in SKAC | Rights/status |
| --- | --- | --- | --- |
| P-001 | Maintainer's Phase 0 master specification in this session | Independently authored English requirements, architecture and plans | SKAC policy GPL-3.0-only; accepted product direction, no upstream software imported |
| P-002 | BBB `bf5822b2f4822e2722da7d9a2818482e5dfdd87b` | Component/dependency/board/UX research plus audited console adaptation (P-012) | GPL v3 root notice verified; file-level/transitive audit required before future code/assets reuse |
| P-003 | A original main `87471f2c986f09b6415f472be1ee4be6d68117cf` | Interoperability inspiration and licensing inspection | No explicit license detected; no source/tests/assets imported |
| P-004 | A2 main same SHA; GCM `87470f81156fb85c347efa10d7f79adde7ea5ffd`; experimental `85b97a4234d0bc01f40601e71da5e1af88829a53`; investigation `ec071cbc90956984e797eee9af53ed53a77469fc` | Static branch/security research and independent factual summaries | No explicit license detected; authorship/permission for maintainers' separable contributions unresolved; no copying or porting authorized |
| P-005 | FSF GNU GPL v3 text, BBB LICENSE at P-002 | Verbatim standard license document in root LICENSE | License text's permission to reproduce retained; no BBB implementation imported |
| P-006 | Espressif versioned SDK documentation linked in ARCHITECTURE/SECURITY; v6.0 commit `662a3be354759d9487bf4b1a629fadb766cb1800`; v5.5 `8c750b088c7cd857d079c0eeb495da199b359461` | SDK/security design research | Links and independent summaries only; no SDK source imported |

Phase 0 shipped no SwitchBot constants, wire fixtures, confidential captures, implementation code or third-party web assets. Subsequent independently authored platform code is inventoried below. References were cloned outside the SKAC working tree under a temporary research directory. This repository has independent Git history.

## Incorporation procedure

Before reuse record: source URL/full SHA/path, original author/copyright and exact grant, third-party dependencies/assets and licenses, intended destination, nature of modifications, retained notices, corresponding-source obligations, tests and reviewer. Review whether an apparently maintainer-authored patch depends on unlicensed upstream expression. Until rights are established, mark it research-only and implement independent abstractions from documented interoperability facts and authorized observations; do not mechanically translate or cosmetically restructure protected code.

License clarification is an open maintainer action. This session does not contact upstream authors or contributors. Acknowledgement is transparent credit, not a substitute for permission. Source availability, a GitHub fork or an account-owner contribution does not grant rights over an entire repository.

## Implementation inventory

P-007: components/skac_config, components/skac_store, main, tests/host, scripts/build*, scripts/check-idf.py, scripts/test-host.sh, configs, partitions, config/toolchain.json and .github/workflows/validate.yml are independently authored SKAC platform/build/test material, GPL-3.0-only. No A/A2 implementation, tests or fixtures were used as source. Config codec and commit-marker store are new because BBB's native-struct/non-transactional configuration patterns do not satisfy ADR-010; this is not a needless rewrite of a compatible proven component. No BBB implementation was imported in the first foundation increment; later console reuse is separately audited under P-012. Remaining selective reuse stays subject to per-file audit.

P-008: ESP-IDF v6.0.3 commit `76f5dedd9950a3012fee8fb7d5586df21fc67802` and its exact submodules are external build inputs, not vendored. Official SDK tool manifests select compiler/debug tools; the official CI image is pinned by digest in config/toolchain.json. Source headers and documentation were consulted for public NVS APIs and build integration. SDK component licenses/notices remain upstream's; before firmware distribution inventory the actual linked SDK/transitive/binary library licenses and satisfy applicable source/notice obligations. No distribution is authorized yet.

P-009: components/skac_hardware and tests/host/test_hardware.c are independently authored GPL-3.0-only SKAC code. Reservation facts derive from the pinned official SDK docs/SoC headers listed in HARDWARE.md. No BBB board_config or A/A2 code was imported. The new validator is required because BBB's compile-time board whitelist does not satisfy the accepted board-agnostic requirement.

P-010: components/skac_access, tests/host/test_access.c and docs/ACCESS_CORE.md are independently authored GPL-3.0-only application code, synthetic tests and documentation. Inputs are invented application-level fixture identities, not SwitchBot constants/captures. No reference protocol/session code, tests or implementation structure was copied.

P-011: components/skac_executor, tests/host/test_executor.c and docs/ACTION_EXECUTION.md are independently authored GPL-3.0-only execution code, fake-provider tests and documentation derived from accepted application requirements. No reference GPIO scheduling implementation was copied. BBB's mixed LED/button/action and board-specific GPIO manager does not provide the version-bound/fault-latched boundary of ADR-012; later peripheral/network/console reuse remains selective and audited.

P-012: components/skac_console/skac_console.c and include/skac_console.h adapt BBB components/console_manager source/header at `bf5822b2f4822e2722da7d9a2818482e5dfdd87b`. File/root-license/dependency review completed for this small component: upstream GPL v3 README + LICENSE; no extra per-file notices, managed dependencies or embedded assets. Preserved upstream attribution and GPL/FSF text; modification details in source headers and THIRD_PARTY_NOTICES.md. Direct dependencies are external C/FreeRTOS/system pthread APIs, with linked SDK notices deferred to distribution inventory. tests/host/test_console.c is independently authored GPL-3.0-only material. No A/A2 code or tests were used. This scoped audit does not establish rights over other reference material.

P-013: components/skac_crypto, tests/host/test_crypto.c, tests/host/crypto_config.h, scripts/prepare-host-crypto.py and config/crypto-source.json are independently authored SKAC wrapper/configuration/test/build code. The exact external SDK Mbed TLS/TF-PSA source ce3f3485a121c100f58f36d700cb35b060f6e866 is verified and built unmodified, not vendored; its root/TF-PSA dual Apache-2.0 OR GPL-2.0-or-later license was inspected (Apache-2.0 selected in dependency inventory). Public RFC7914 section 11 vector prefixes are attributed with the IETF notification and BSD-3-Clause data notices, while wrapper/test code remains GPL-3.0-only. No bridge code, private captures or actual secrets used. See THIRD_PARTY_NOTICES.md and CRYPTO_BACKEND.md.

P-014: components/skac_auth, tests/host/test_auth.c and AUTHENTICATION.md are independently authored GPL-3.0-only state/worker/password code, synthetic fixtures and documentation. Crypto calls use P-013; no cryptographic primitive was reimplemented and no BBB auth code, unlicensed source or live credential was imported. BBB's optional Basic/unsalted SHA256/export behavior is incompatible with ADR-015, which justifies the independent bounded auth boundary. OWASP references inform design only; no sample implementation copied.
