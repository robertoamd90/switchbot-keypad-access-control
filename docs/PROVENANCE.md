# Provenance inventory

Method: **independent implementation with documented provenance**. The same development agent inspected references; this is not a formally separated clean-room process. Attribution, new architecture and rewriting are not legal guarantees.

Full immutable source links and branch metadata are in [REFERENCE_ANALYSIS.md](REFERENCE_ANALYSIS.md). Inspection date: 2026-11-27. Maintain this inventory in the same PR as any incorporation.

| ID | Material / exact source | Use in SKAC | Rights/status |
| --- | --- | --- | --- |
| P-001 | Maintainer's Phase 0 master specification in this session | Independently authored English requirements, architecture and plans | SKAC policy GPL-3.0-only; accepted product direction, no upstream software imported |
| P-002 | BBB `bf5822b2f4822e2722da7d9a2818482e5dfdd87b` | Static component/dependency/board/UX research only | GPL v3 root notice verified; file-level/transitive audit required before future code/assets reuse |
| P-003 | A original main `87471f2c986f09b6415f472be1ee4be6d68117cf` | Interoperability inspiration and licensing inspection | No explicit license detected; no source/tests/assets imported |
| P-004 | A2 main same SHA; GCM `87470f81156fb85c347efa10d7f79adde7ea5ffd`; experimental `85b97a4234d0bc01f40601e71da5e1af88829a53`; investigation `ec071cbc90956984e797eee9af53ed53a77469fc` | Static branch/security research and independent factual summaries | No explicit license detected; authorship/permission for maintainers' separable contributions unresolved; no copying or porting authorized |
| P-005 | FSF GNU GPL v3 text, BBB LICENSE at P-002 | Verbatim standard license document in root LICENSE | License text's permission to reproduce retained; no BBB implementation imported |
| P-006 | Espressif versioned SDK documentation linked in ARCHITECTURE/SECURITY; v6.0 commit `662a3be354759d9487bf4b1a629fadb766cb1800`; v5.5 `8c750b088c7cd857d079c0eeb495da199b359461` | SDK/security design research | Links and independent summaries only; no SDK source imported |

No SwitchBot constants, wire fixtures, confidential captures, implementation code or third-party web assets are shipped. References were cloned outside the SKAC working tree under a temporary research directory. This repository has independent Git history.

## Incorporation procedure

Before reuse record: source URL/full SHA/path, original author/copyright and exact grant, third-party dependencies/assets and licenses, intended destination, nature of modifications, retained notices, corresponding-source obligations, tests and reviewer. Review whether an apparently maintainer-authored patch depends on unlicensed upstream expression. Until rights are established, mark it research-only and implement independent abstractions from documented interoperability facts and authorized observations; do not mechanically translate or cosmetically restructure protected code.

License clarification is an open maintainer action. This session does not contact upstream authors or contributors. Acknowledgement is transparent credit, not a substitute for permission. Source availability, a GitHub fork or an account-owner contribution does not grant rights over an entire repository.
