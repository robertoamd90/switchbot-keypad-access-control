# Historical pre-correction document — superseded

Not current instructions. See ../V1_RECOVERY_PLAN.md and the current document with this name. Relative links below retain their original historical context.

# Open questions and gate register

Consolidated final-review register. Implementation proceeds under the maintainer’s subsequent authorization; routine engineering decisions are documented as they are resolved. All original questions were unresolved at Phase 0 unless noted. A blocker applies to the specified gate, not automatically to all independent work. Owner “maintainer” means a decision/evidence source is needed; no external messages have been sent.

| ID | Question / next evidence | Owner | Gate/status |
| --- | --- | --- | --- |
| L1 | Can original/fork contributors explicitly grant compatible reuse rights? Which separable patches are owned by whom and derivative of what? | Maintainer/rights holders | Blocker to affected reuse; independent implementation continues |
| L2 | Audit exact BBB files, managed packages and web assets/notices before import | Implementer + maintainer | Console source/header audit completed (P-012); all other candidates still require per-file/transitive audit |
| P1 | Which GCM branch and private capture set is authoritative? Focused branch is a research candidate only | Maintainer | Before M3 design freeze |
| P2 | Can compatible protocol/link protections demonstrate adequate authenticity/integrity/replay defense despite 16-bit tags and request/reply nonce reuse? | Security reviewer + maintainer | **Production access-control release blocker**; no weakened verification |
| P3 | Exact Touch hardware/firmware, authorized test device, reset/association state and optional genuine-lock/capture availability? | Maintainer | Before physical M3 research; no production access test |
| P4 | Provisioning cloud/account dependency, key generation/rotation and GCM provisioning compatibility? | Protocol research | Before provisioning claim/M3 |
| P5 | Credential identifier lifecycle after delete/re-enroll/re-pair/reset; Lock/battery semantics? | Protocol research | Before M4 real identity mappings and feature claims |
| T1 | IDF v6.0.3 development baseline selected (ADR-009); both target builds passed. Required NimBLE roles/coexistence and crypto backend suitability still need evidence | M1 implementer | Partially resolved: build baseline verified, radio/hardware validation open |
| H1 | Flash minimum, OTA/history/security partitions and measured RAM/task budgets? | M1/M2/M7 | Before binary compatibility promise; 4 MB is hypothesis |
| H2 | Module-specific flash/PSRAM/USB/JTAG/strap reservations and unknown-board declarations? | Hardware engineer | Before accepting templates/output profiles |
| H3 | External relay bias/driver and safe boot/power/reset behavior; wiring/recovery without button? | Hardware engineer + maintainer | Before hardware compatibility/physical access use |
| S1 | Ownership bootstrap, mandatory authentication, encrypted admin transport, browser certificate UX, KDF/session/CSRF policy? | Security/UI implementer | Before exposed admin functionality in M1 |
| S2 | Secret-store protection, signed-update trust, eFuse/security profiles, physical threat scope and recovery policy? | Security maintainer | ADRs before affected M1/M7 features; production gate M8 |
| S3 | Private vulnerability reporting and support/maintenance ownership? | Maintainer | Before public distribution |
| A1 | Final capacities, pulse/retrigger policy, max local/session latency and overload guarantees? | M2/M5 implementer | Proposed values in API_CONTRACTS.md; measure before acceptance |
| D1 | Persistent history retention, flash wear/loss policy and privacy-aware export? | M6 implementer | Before persistent history claim; bounded RAM first proposed |
| G1 | Contributor sign-off policy (DCO/CLA), versioned docs/support policy? | Maintainer | Governance before public contribution intake |

## Decisions needed before the next authorized scope

M1 implementation is authorized. Development SDK v6.0.3 is selected and builds on both initial targets. Ownership/admin transport must be established before exposure; exact BBB imports still require documented file/license audit. No need to reconsider accepted native/local/board-agnostic decisions without a concrete blocker.

Before M3: confirm branch/capture authority, hardware authorization and evidence handling, rights for any material beyond technical facts, independent protocol design and security review scope. Adequacy cannot be inferred from a branch name or waived by calling the feature experimental on a production access system. If protocol security cannot meet requirements, keep production release blocked and decide separately whether to pursue isolated non-actuating research.

Before public launch or production deployment: separate explicit approval plus resolved licensing/security/hardware prerequisites, private reporting channel, update trust/recovery and accurate supported-device claims. This task authorizes none of those actions.

## Review additions during implementation

| ID | Item | Status / evidence |
| --- | --- | --- |
| R1 | Physical configuration/power-cut tests and module reservation policy | Open; host fault-injection passed, no physical hardware accessed |
| R2 | Future schema migration and Unicode names | Open; v1 rejects unknown schema, names initially printable ASCII; no silent migration |
| R3 | Hosted private CI result and developer build portability | Resolved for first foundation increment: hosted CI run 46045105484 passed host and both targets. Repeat affected checks on subsequent increments; hardware portability remains unproven |
| R4 | Firmware distribution dependency/notices audit | Open before distribution; SDK remains external, no public binaries/releases |
| R5 | Rollback boot-health and config compatibility policy | Open before OTA; rollback flag alone does not demonstrate recovery |
| R6 | Conservative GPIO exclusions and persisted module metadata | Initial validator implemented and host-tested; no overrides. Review usability for built-in LEDs, input bias, module declarations and hardware recovery before enabling physical outputs. |
| R7 | Policy persistence and atomic hardware/policy integration | Planner binds hardware generation and policy revision; unified durable application configuration, provider reference validation, slot lifecycle and stale-plan rejection in executor remain implementation work. |
| R8 | Trusted event minting and local ingress IDs | Public events have no validation flag; no production verifier exists. Final review must establish real authenticity/freshness evidence, unique boot ID generation and dispatcher ownership before physical authorization. |
| R9 | Runtime action integration and tick/watchdog bounds | Generic executor passes fake-provider tests; native GPIO/provider handles, bounded MQTT worker, dispatcher task, tick interval/jitter, authenticated fault acknowledgment and physical safety remain implementation/validation work. No real actuation enabled. |
| R10 | Diagnostic streaming privacy and native concurrency | Audited BBB ring now accepts fixed messages only; authenticated SSE/backpressure/boot cursors, native critical-section timing and end-to-end SDK log redaction remain integration/validation work. |
| R11 | Administrative trust bootstrap and measured crypto costs | Concrete proposal in ADMIN_SECURITY_DESIGN.md: physical USB ownership, HTTPS-only administration, per-device identity, bounded sessions/KDF worker. Browser certificate trust UX, native cost/lock contention, entropy lifecycle and protected storage require validation before endpoint exposure. |
| R12 | Real cryptographic primitive evidence and runtime RNG | Pinned PSA wrapper/KAT implemented; boot code brackets initialization before peripheral ownership. Host symmetric vs native driver configs differ. Native KAT execution, strong post-boot RNG adapter (native PSA currently calls hardware RNG directly; see CRYPTO_BACKEND.md), KDF cost/watchdog/crypto-lock contention and TLS/secret-store integration remain required. |
| R13 | End-to-end authentication and worker/facade integration | Internal owner/session state, real KDF worker function and CSRF recovery implemented/tested; protected owner persistence/coordination now exists; a static native worker now exists but no live owner loop, native RNG, USB ownership or HTTPS/origin/cookie facade exists. Review 120-second worker bound, five-second grants, login load/watchdog and protected nonce delivery before exposing UI. |
| R14 | Protected storage/provisioning and layout transition | Initial typed owner store and guarded SDK adapter implemented. Native flash/key protection and power-cut tests, safe key/ownership provisioning, physical crash tests and live worker/facade integration, other secret schemas and physical rollback limits remain open. 4m-dev-v2 is incompatible with v1; no migration/production profile is approved. Generic unprotected devices keep administration closed. |
| R15 | End-to-end password rotation and pending-record ownership | Internal coordinator now revokes before durable CAS save and locks on ambiguous failure; host fault/session tests pass. Actual worker adapter now exists; live owner integration, originating-session binding/expiry of staged records, fresh HTTPS/CSRF commit authorization, native timing and physical crash tests remain open before exposing password change. |
| R16 | Native authentication worker scheduling/resource bounds | Static single-slot worker implemented with real-crypto/pthread-shim control-flow tests and native boot composition. Real FreeRTOS timing/stack/heap/watchdog, crypto-lock contention, client-abandonment draining and owner-loop integration remain required. Idle priority/time slicing does not establish standalone latency guarantees. |
