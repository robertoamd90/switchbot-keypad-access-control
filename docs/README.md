# Documentation map

Start with the section for what you need. Documents in `docs/` describe the current firmware; `evidence/` holds measurements and acceptance records; `history/` holds superseded plans and old records, kept for reference only.

## Using SKAC

| Document | Read it to |
| --- | --- |
| [Quickstart](BETA_QUICKSTART.md) | Install, connect Wi-Fi, pair a keypad, configure outputs and actions, recover |
| [Hardware](HARDWARE.md) | Check supported chips, board templates, GPIO rules and electrical limits |
| [Security](SECURITY.md) | Understand the trust boundaries and report a vulnerability |
| [Release notes](releases/) | See what each release contains and its known limits |

## Working on SKAC

| Document | Read it to |
| --- | --- |
| [AGENTS.md](../AGENTS.md) | Follow the project rules (binding for people and AI agents) |
| [Implementation status](IMPLEMENTATION_STATUS.md) | Know what works today and on which hardware |
| [Roadmap](ROADMAP.md) | Know the next work and its acceptance criteria |
| [Open points](OPEN_QUESTIONS.md) | See unresolved questions and what evidence closes them |
| [Decisions](DECISIONS.md) | Find the ADR in force for a topic (index at the top) |
| [Development](DEVELOPMENT.md) | Build, test, package, release and publish the web installer |
| [Validation](VALIDATION.md) | Plan tests and record evidence |
| [Resource plan](RESOURCE_PLAN.md) | Respect the RAM/heap model and the residual issues R1–R6 |

## How it works

| Document | Topic |
| --- | --- |
| [Project specification](PROJECT_SPEC.md) | Required V1 capabilities |
| [Architecture](ARCHITECTURE.md) | Runtime composition and configuration authority |
| [API contracts](API_CONTRACTS.md) | HTTP API, limits, backup and restore formats |
| [UX flows](UX_FLOWS.md) | Keypad, output, action and association pages |
| [Access core](ACCESS_CORE.md), [action execution](ACTION_EXECUTION.md) | Access decisions and action execution |
| [Phase B design](PHASE_B_DESIGN.md) | Schedules, conditions, single use and the action engine |
| [Diagnostics](DIAGNOSTICS.md) | Console and access history |
| [Protocol research](PROTOCOL_RESEARCH.md) | Keypad Touch wire facts and evidence rules |
| [Crypto backend](CRYPTO_BACKEND.md) | Pinned PSA primitives |

## Licensing and distribution

[License policy](../LICENSE_POLICY.md) · [Third-party notices](../THIRD_PARTY_NOTICES.md) · [Provenance](PROVENANCE.md) · [Distribution review](DISTRIBUTION.md) · [Firmware notices](FIRMWARE_NOTICES.md) · [Installer notices](INSTALLER_NOTICES.md) · [License texts](distribution/licenses/README.md)

## Evidence

- [Phase B](evidence/phase-b/README.md) and its increments [B1](evidence/phase-b-b1/README.md), [B2a](evidence/phase-b-b2a/README.md); [resource baseline S0](evidence/resource-s0/README.md)
- Build qualification: [ESP32-S3](evidence/ESP32_S3_QUALIFICATION.md), [ESP32-C6](evidence/ESP32_C6_QUALIFICATION.md), [ESP32-C5](evidence/ESP32_C5_QUALIFICATION.md)
- [MQTT payload resources](evidence/MQTT_PAYLOAD_RESOURCES.md)
- Investigations: [firmware stability](evidence/FIRMWARE_STABILITY.md), [Touch stability](evidence/TOUCH_STABILITY_INVESTIGATION.md), [following credentials](evidence/TOUCH_FOLLOWING_CREDENTIALS.md), [MQTT Manual Test](evidence/MQTT_RUNTIME_INVESTIGATION.md), [RAM audit](evidence/RAM_EFFICIENCY_AUDIT.md), [HTTP action resources](evidence/HTTP_ACTION_RESOURCES.md), [access profiles resources](evidence/ACCESS_PROFILES_RESOURCES.md)
- Test benches: [embedded UI](../tests/browser/README.md), [C3 QEMU HTTPS](../tests/qemu/http_tls/README.md); board templates: [hardware/templates](../hardware/templates/README.md)

## History (not instructions)

[Implementation log](history/IMPLEMENTATION_LOG.md) · [V1 recovery plan and BBB reuse inventory](history/V1_RECOVERY_PLAN.md) · [Phase 0 report](history/PHASE0_REPORT.md) · [Reference analysis](history/REFERENCE_ANALYSIS.md) · [Pre-V1 roadmap](history/PRE_V1_ROADMAP.md) · [Pre-V1 open questions](history/PRE_V1_OPEN_QUESTIONS.md) · [Candidate 7bc077c](history/BETA_CANDIDATE_7BC077C.md) · [Functional review 2026-11-28](history/FUNCTIONAL_REVIEW.md) · [B2b preparation](history/PHASE_B_B2B_PREPARATION.md) · [Action engine assessment](history/ACTION_ENGINE_EVOLUTION.md) · [Keypad credential management research](history/KEYPAD_MAINTENANCE.md) · Deferred components: [admin security design](history/ADMIN_SECURITY_DESIGN.md), [authentication core](history/AUTHENTICATION.md), [auth worker](history/AUTH_WORKER.md), [protected storage](history/PROTECTED_STORAGE.md)
