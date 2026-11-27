# Architecture decision records

Accepted requirements originate in the maintainer's Phase 0 specification. Proposed implementation choices remain subject to measured validation; none implies firmware is implemented. Every future significant decision must include the fields used here and preserve prior history when superseded.

## ADR-001 — Native local appliance

- **Status:** Accepted.
- **Context:** Access decisions must survive loss of every network service.
- **Alternatives:** ESPHome automation, Home Assistant authorization, native ESP-IDF with local policy.
- **Decision:** Native ESP-IDF, no ESPHome/Home Assistant dependency; ESP32 owns local credential resolution/rules/GPIO; MQTT optional, HA later.
- **Rationale:** Explicit ownership and bounded local behavior support appliance UX and outage resilience.
- **Evidence:** Maintainer accepted decisions and standalone acceptance criteria; BBB native components at the pin in REFERENCE_ANALYSIS.md.
- **Consequences:** Must own provisioning, web, storage, updates, testing and resource budgets; external outages cannot gate GPIO.

## ADR-002 — Initial scope and independent protocol

- **Status:** Accepted.
- **Context:** Protocol uncertainty and unlicensed research references require narrow scope and traceable facts.
- **Alternatives:** Fork/port reference, support all models initially, independent Touch-first implementation.
- **Decision:** Touch first; independently implement protocol using documented provenance; separate transport, interpretation/security and app dispatch.
- **Rationale:** Reduce unsupported claims and coupling while retaining transparent credit.
- **Evidence:** Master specification; A/A2 no detected explicit license at pinned trees.
- **Consequences:** No unlicensed code/tests/assets copied; branch/capture authority and authorized evidence are M3 gates; mandatory acknowledgement retained; not a clean-room claim.

## ADR-003 — Hardware configuration and build identity

- **Status:** Accepted direction; validation design proposed.
- **Context:** BBB profiles hard-code pins and board-named release artifacts.
- **Alternatives:** Compiled per-board firmware; unrestricted runtime GPIO; constrained runtime hardware manager.
- **Decision:** Binaries by SoC/memory/layout, runtime validated pins/templates; generic first boot with no arbitrary output. Initial validation proposals ESP32/C3.
- **Rationale:** Portability without sacrificing capability/reservation checks.
- **Evidence:** BBB board_config.c/Kconfig, boards.json and OTA generator at pinned commit.
- **Consequences:** Need SoC plus module reservation policy, safe recovery and physical boot measurements; software cannot infer all wiring.

## ADR-004 — Default deny and protocol security gate

- **Status:** Accepted security requirement; adequacy unresolved and production-blocking.
- **Context:** CTR is unauthenticated; focused GCM branch uses 16-bit tag and same request/reply nonce.
- **Alternatives:** Decrypt-only acceptance, assume GCM security, require demonstrated compatible guarantees.
- **Decision:** Invalid/unknown/ambiguous/unauthenticated events cannot authorize outputs. No verification downgrade. Block production release without adequate demonstrated security.
- **Rationale:** Compatibility success cannot prove authenticity or replay resistance.
- **Evidence:** Static aes_ctr.cpp/gcm_session.cpp inspection and branch README security limits at GCM pin.
- **Consequences:** M3 may remain research-only; short-tag throttling/session checks cannot be described as full authentication.

## ADR-005 — Selective infrastructure reuse and licensing

- **Status:** Accepted.
- **Context:** BBB offers native appliance infrastructure but includes target coupling and different security defaults.
- **Alternatives:** Wholesale copy, rewrite every facility, selective audited adaptation.
- **Decision:** GPL-3.0-only for SKAC-authored material; selective BBB reuse with notices/provenance; no purported relicensing of unresolved third-party material.
- **Rationale:** Reuse proven concepts without reproducing board/security limitations or assuming rights.
- **Evidence:** BBB LICENSE/README and inventory; root LICENSE_POLICY.md.
- **Consequences:** File-level/transitive audit before imports; preserve version grants and authorship; no code imported in M0.

## ADR-006 — ESP-IDF/NimBLE candidate baseline

- **Status:** Proposed; freeze only after M1 evidence and maintainer review.
- **Context:** BBB lockfiles use IDF 6.0.0; loose manifests do not prove older-version support. Keypad server roles differ from BBB scanner.
- **Alternatives:** v6.0 at `662a3be354759d9487bf4b1a629fadb766cb1800`; v5.5 at `8c750b088c7cd857d079c0eeb495da199b359461`; automatic latest SDK.
- **Decision:** Recommend v6.0/NimBLE compatibility spike and reviewed current patch selection; v5.5 fallback only for a concrete blocker.
- **Rationale:** Minimize evidenced infrastructure porting cost; do not select merely by newest version.
- **Evidence:** BBB lockfiles/configs/README; versioned Espressif NimBLE docs linked in ARCHITECTURE.md.
- **Consequences:** Test ESP32/C3 role coexistence, memory, GPIO drivers and crypto API; no build/compatibility result claimed.

## ADR-007 — Bounded asynchronous side channels

- **Status:** Accepted independence requirement; detailed semantics proposed.
- **Context:** Logging, flash, web and broker activity can stall embedded access handling.
- **Alternatives:** Synchronous fan-out in BLE callback; independently bounded workers and one local output owner.
- **Decision:** Local ordered access/output path; bounded asynchronous MQTT/history/diagnostics, immutable config snapshots, explicit overflow outcomes.
- **Rationale:** Deterministic action ownership and measurable network-independent latency.
- **Evidence:** Standalone requirements and BBB direct BLE→GPIO/MQTT dependencies; proposed contracts.
- **Consequences:** Set capacities/deadlines from measurements; no promise of distributed exactly-once delivery or durable audit.

## ADR-008 — Private bootstrap and staged publication

- **Status:** Accepted.
- **Context:** New project has unresolved protocol rights/security and no firmware validation.
- **Alternatives:** Public launch/releases during bootstrap; private research and explicit later gates.
- **Decision:** Independent private repository/main; authorized documentation commit/push only. No releases, Pages deployment or production flashing without separate approval.
- **Rationale:** Match scope and avoid presenting planned functionality as a product.
- **Evidence:** Explicit maintainer Phase 0 authorization.
- **Consequences:** No publishing workflows in bootstrap; first implementation and M3 require scope/gate review.
