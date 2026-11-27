# Architecture

Accepted direction: native ESP-IDF, standalone, local-first and board-agnostic. Initial config/store components are implemented; see IMPLEMENTATION_STATUS.md. Component grouping, budgets and interfaces below are **proposed**, not implemented or frozen. BBB evidence is in REFERENCE_ANALYSIS.md.

## Component boundaries

Use ESP-IDF `components/<name>` conventions and a small `main` composition root in M1; do not create empty production directories during Phase 0. Prefer one component per coherent ownership boundary; merge small helpers until a real separate dependency or test boundary exists.

| Layer | Proposed components and ownership |
| --- | --- |
| Platform | hardware_manager (GPIO capability/configuration ownership); config_store (versioned snapshots/secrets/migrations); connectivity (Wi-Fi lifecycle); mqtt_service (optional output worker); diagnostics (redacted ring); ota_manager (maintenance/update lifecycle) |
| Device | ble_transport (NimBLE lifecycle and bounded frames); keypad_provisioning (authorized setup); switchbot_protocol (independent parser/session interpretation); protocol_security (crypto verification and evidence classification) |
| Application | access_core (dispatcher, credential/identity registry and deterministic rules initially together); action_executor (sole action scheduling owner); gpio_actions (sole operational relay writer via validated hardware handles); access_history (structured bounded records) |
| Interface | admin_server (auth policy, REST, embedded UI and SSE adapters); not a policy decision engine |

Security/parser separation can initially be internal modules in one protocol component, with explicit interfaces; no need for an abstract driver framework. GPIO capability validation and provisioning are not interchangeable. MQTT action provider is an adapter to mqtt_service, not a second broker client.

```mermaid
flowchart LR
  K[Keypad Touch] --> B[BLE transport]
  B --> P[Protocol and security verification]
  P --> E[Validated normalized events]
  E --> C[Credential resolution and rules]
  C --> A[Action executor]
  A --> G[GPIO provider]
  A --> Q[Bounded MQTT worker]
  E --> H[Asynchronous access history]
  W[Authenticated administration] --> V[Validated configuration snapshots]
  V --> C
  V --> G
```

## Scheduling and resource ownership

BLE callbacks perform bounded parsing/enqueue work and never wait on HTTP, MQTT, flash writes or relay pulses. Only verified application-eligible events reach access_core. One access task orders accepted events by local ingress sequence and evaluates each against an immutable configuration revision. One output scheduler owns relay state/deadlines; monotonic timing, no task sleep per pulse. MQTT runs independently; enqueue success is not broker delivery. Diagnostics/history use nonblocking bounded handoff and explicit loss counters.

Queue capacity, task stacks and timing budgets must be established on ESP32/C3 in M1–M5. Proposed starting test limits are in API_CONTRACTS.md; they are not protocol constants or measured guarantees. On overload reject new access work and count it; do not silently evict pending physical actions or replay them after reboot. Never hold config/NVS/network locks across access processing. Use fixed maximum object counts and bounded payload lengths; reject excess rather than unbounded allocation. Track minimum heap/largest block and task high-water marks under concurrent BLE/Wi-Fi/UI/OTA load.

## Startup, failure and maintenance

Boot: keep arbitrary pins unconfigured → validate persisted schema/target/reservations → prepare reviewed inactive output levels → initialize local core → start independent networking and protected administration. Invalid hardware config enters safe recovery with no configured access outputs; do not erase everything or select guessed pins. No LED/button is required for operation. Serial reflashing remains the ultimate documented recovery path; network recovery needs an authenticated ownership bootstrap design.

Local access starts without network association. BBB's Wi-Fi helper explicitly stops/restarts BLE scanning in a workflow; SKAC must not transplant that coupling into runtime access. OTA may require an explicit maintenance window and temporary loss of access; define this separately from normal network outages, disable new actions, settle pulses safely and document availability. Do not claim live service through reboot. Rollback must account for compatible configuration versions.

## Persistence

Proposed config_store: versioned serialized snapshots with generation, schema version, target/layout compatibility and integrity checks; staged write and committed-generation recovery. NVS is a candidate, not proof of cross-namespace transactions. Keep sensitive material in a separately protected store; ordinary exports omit secrets and password verifiers. Validate a full candidate before applying; GPIO changes never silently energize outputs and unsafe migrations require explicit recovery. Reset semantics and restore are specified in API_CONTRACTS.md.

Access history: RAM ring first; evaluate optional dedicated persistent journal/ring with batching, wear budget and recoverable records. Do not reuse diagnostic text as audit records. Device boot ID plus monotonic time is authoritative for local ordering; wall-clock is nullable with quality metadata. Persistence failures cannot block or change authorization. History is best-effort, not a tamper-proof forensic log.

## Baseline recommendation (Phase 0; superseded for development by ADR-009)

Recommend ESP-IDF v6.0 (`662a3be354759d9487bf4b1a629fadb766cb1800`) for the M1 compatibility spike because BBB lockfiles and configs already target 6.0.0, not because it is newest. NimBLE is the proposed BLE host. BBB enables central/observer roles; keypad runtime needs peripheral/GATT server and advertising, with central role potentially needed for provisioning. Prove role coexistence, callback/memory behavior and crypto APIs on both targets before freezing the baseline. v5.5 (`8c750b088c7cd857d079c0eeb495da199b359461`) is a fallback candidate with porting costs; no SKAC build has tested either. Use minimal reviewed defaults, not BBB's full generated sdkconfigs.

Reference: [ESP-IDF 6.0 NimBLE APIs](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32/api-reference/bluetooth/nimble/index.html) and [5.5 NimBLE APIs](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/bluetooth/nimble/index.html). Final patch/support/security status must be checked at M1 selection time.

Current development SDK is the v6.0.3 patch at `76f5dedd9950a3012fee8fb7d5586df21fc67802`; config/toolchain.json is authoritative. Hardware and BLE validation remain open.

Protected owner persistence now has a separate typed component/native adapter; PROTECTED_STORAGE.md and ADR-016 define exclusive partition ownership and closed failure behavior. Nonsecret hardware config and protected owner records remain separate schemas. Storage work never belongs to the access task. The development layout is 4m-dev-v2; initial ownership, other secrets, native security provisioning and integration remain open.

The owner/session coordinator lives inside skac_owner_store, sharing its single persistence owner rather than introducing another task or abstraction framework. It owns the auth state and durable generation together; authorized replacement revokes before storage IO. No live owner instance is composed at boot yet. See AUTHENTICATION.md/ADR-017.

A static native authentication worker now starts blocked at boot after the crypto check, with one completion-owned slot and no requests/account/listener. See AUTH_WORKER.md/ADR-018. The future admin owner serializes handlers and polls completions; it never moves KDF/network/storage work onto local-access tasks. Worker priority and stack are provisional until hardware contention/latency measurements.
