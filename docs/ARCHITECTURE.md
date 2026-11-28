# Architecture — current V1

Accepted direction: KISS, BBB-based native ESP-IDF, standalone and board-agnostic. ADR-019 supersedes the advanced administration prerequisites; V1_RECOVERY_PLAN.md is the current reuse/disposition inventory.

## Small practical composition

| Area | Implementation direction |
| --- | --- |
| Wi-Fi/AP | Adapt BBB wifi_manager, its provisioning/handoff/recovery UI and NVS helpers; remove hard BLE scanning stop/start and board-button coupling |
| Local administration | Adapt BBB web_manager/index.html/auth_manager over HTTP, retaining useful handlers/layout; remove BBB button-device routes, board assumptions and secret exports; optional BBB authentication, off by default |
| Touch interoperability | Independent ESP-IDF BLE/protocol code from documented fork/GCM research facts; transport/parsing/verification separate from local actions, without a generic protocol framework |
| Configuration/hardware | Retain existing skac_config/skac_store and skac_hardware where useful; adapt BBB per-component settings persistence for Wi-Fi/admin/MQTT; ordinary NVS permitted |
| Local access | Integrate existing skac_access registry/planner and skac_executor; one local output owner, runtime validated pins, unknown credentials denied |
| Optional outputs/observability | Adapt BBB mqtt_manager and SSE handlers; retain audited skac_console; use the selected-size persistent access-history store |
| Delivery | BBB manual OTA and private installer/package tooling are adapted by SoC/layout, with no public deployment |

No mandatory custom owner service, certificate subsystem, entropy framework or encrypted-owner store. Existing advanced auth/store code is retained as deferred material, not a runtime prerequisite. No new abstraction layer without an immediate requirement. Keep the current SDK pin; no dependency upgrade is needed for recovery.

## First use and failures

Flash → configuration AP → local HTTP setup → administrator/Wi-Fi settings → Touch association/events. Configuration and Wi-Fi are available without an account by default. A visible optional-auth switch follows BBB; enabling it requires confirmed credentials, and subsequent requests are checked until explicitly disabled. Recovery AP does not erase ownership/settings after a storage error. The shared lab AP default and explicit AP/auth controls are implemented; actual network recovery/outage acceptance remains separate. Document trusted-network assumptions and HTTP interception risks.

Missing/unconfirmed hardware configuration leaves outputs disabled while AP/web diagnostics remain available. Provisioning must not depend on advanced security fuses or encryption keys. The V1-A composition now starts BBB auth, Wi-Fi/AP and HTTP without the old protected-store/worker/primitive-KAT gates. Advanced component sources/history remain retained outside the live V1 startup path.

BLE delivers normalized events to local credential/rule processing and GPIO execution; MQTT/history/UI observe through bounded work. Network loss or AP activation must not stop Touch handling. BBB wifi_manager's direct ble_access_scan_stop/start coupling was removed. Do not hold network/storage locks during local access or sleep for relay pulses.

## Verification boundary

Implement the existing wire protocol and available GCM checks correctly. Keep verification outcomes/evidence separate from application actions. The public strict skac_access boundary accepts AUTHENTICATED_FRESH and rejects LIMITED_NATIVE; ADR-025 implements a separate internal native admission path retaining LIMITED_NATIVE for correctly verified existing-device events. Do not silently relabel limited assurance as stronger proof. Diagnostic method/reference display on authorized isolated hardware can proceed first; malformed/failed checks never authorize outputs. No manufacturer protocol redesign is planned.

Hardware identity is SoC plus genuine flash/layout constraints, with pins as runtime data. Current 4m-dev-v2 is an existing development layout, not a mandatory encrypted-production profile; layout simplification/compatibility is decided with the next code increment, without silently migrating devices. Hardware safety and actual supported boards still require measurements.


## Diagnostic baseline (ADR-022, extended by ADR-025)

The live composition starts reused BBB Wi-Fi/auth/web and independent native `touch_manager`. Pure bounded `skac_touch` owns runtime decode/verification/session replies, with no HTTP/NVS/GPIO dependencies. The native adapter owns up to four associations and three concurrent BLE links, independent per-peer key/nonce/session/timeout state, active discovery (eight candidates), and twelve source-labelled normalized RAM records; a separate transient 10 KiB-stack provisioning worker owns TLS/cloud/NimBLE-central work. HTTP only queues explicit association requests and snapshots nonsecret state. Runtime GATT never calls the account/cloud code. Account token/communication key are transient; active/candidate shared keys and mapping generation use versioned ordinary NVS. Interrupted association is reported uncertain and may need retry. Library crypto/transport/actual keypad behavior have separate validation evidence in IMPLEMENTATION_STATUS.md. ADR-025 now integrates registry/planner/executor and explicit runtime output settings; physical relay/load acceptance remains pending.


ADR-023 restores the actual BBB front-end interaction baseline. HTTP keeps network scan/AP helpers and captive-portal redirection from BBB; cloud account/list work stays in the bounded native setup worker. The independently authored wizard retains only a ten-minute RAM account token on the ESP, uses account names plus visible model/family/MAC, and pairs only an account-matched nearby candidate. Runtime GCM/event ownership is unchanged. No scope removal, UI framework or advanced ownership system is introduced.

## Multiple keypads (ADR-024)

A small fixed registry replaces singleton transport state; this is not a new device framework. Persist a versioned private NVS table, loading the earlier single-pair record only when the new table is absent. Corrupt new-format data does not resurrect old associations. Pairing generations advance per device; provisioning one cannot replace another's key. JSON exports contain names/MAC, status, generations and battery snapshots/age, never keys. CRC detects corruption, not malicious modification of ordinary NVS. No Wi-Fi settings are erased. Capacity is four associations/three simultaneous links, subject to physical validation.

One bounded access policy serves all registered keypads, avoiding a policy copy per device. ADR-029 sets C3 to 64 credentials/68 rules and ESP32/default host to 128/132, with 32 shared actions on both. Lookup remains `(keypad, pairing_generation, method, reference)`. Lock rules explicitly name keypad/generation. A per-device binding update removes only that device's credential/rule mappings, preserving other devices/shared actions. Dispatcher sequence and monotonic time are controller-global, not wire counters; do not directly feed independent device counters into the existing global high-water check. The native facade is wired to GPIO/MQTT providers; physical relay acceptance remains pending.

Enhanced fingerprint IDs remain independent references; both may deliberately select the same action. Optional person metadata is not necessary. Scheduled bounded discovery refreshes advertised battery while links are idle; unavailable/cached readings are labelled honestly. A second physical Touch is required to validate concurrent/interleaved behavior, not to continue independent local registry/UI work.

## Current V1 access/runtime facade (ADR-025)

`access_manager` composes the existing registry/planner/executor, one shared settings/policy object, a fixed 32-event input queue and 16-publication output queue. A priority-6 local task processes verified native events and ticks output deadlines every 10 ms when idle. HTTP snapshot/commit uses a short mutex; network/JSON serialization/flash persistence run outside it. Ingress carries the configuration revision, so an event queued before a rule edit cannot authorize under the replacement policy. Broker work has its own lower-priority task and online-only non-retained QoS 0 submission. Original monotonic age is bounded to two seconds at admission/submission checks; stale revisions, busy/disconnected work drop. This is not broker-delivery timing or exactly-once execution. Actual scheduling/flash/RF timing is not inferred from these software periods.

Native GPIO sets the inactive latch before enabling output direction. The runtime board template declares exposed pins; output selection cannot declare exposure. Disabled outputs stop/release pins, and unrelated enabled actions remain eligible; SoC/reservation/conflict validation remains mandatory. The board wiring and behavior before firmware initialization still require hardware review. No outputs are selected by default. Changing pins/polarity or applying a hardware template disables affected credential assignments until reviewed. Pulse retrigger does not extend an active pulse.

Ordinary NVS partition `config`, namespace `access` stores a compact target-bound profile in two 2048-byte-chunk banks and an authoritative CRC-checked manifest. Staged readback precedes authority change. Corrupt manifests never load old JSON; legacy JSON loads read-only until a later explicit post-boot-verification save migrates it. Access secrets remain separate. Binary backup/validation/restore streams the same nonsecret profile within 24 KiB; legacy JSON request parsing is capped at 8 KiB on C3/40 KiB on ESP32. Reads stream JSON from one stable settings snapshot with a 1024-byte HTTP coalescer, avoiding a full cJSON profile tree. Flash/network operations occur outside the execution mutex. Startup/restore validate before driving pins; errors leave candidates inactive, and corrupt startup state leaves outputs unconfigured. Cross-store removal and power cuts require the actual hardware matrix.

Native admission explicitly retains LIMITED_NATIVE; strict public evaluation is unchanged. Failed/unknown/malformed cryptography never enters the local action queue. The native transport owns the verification boundary; local actions cannot be injected through an HTTP event endpoint. Automatic credential discovery retains 32 recent normalized observations in RAM with oldest eviction; saving a named configuration is explicit. Identity grouping is optional.

Diagnostics use the existing fixed-code ring, adapted BBB async SSE, 48 retained records, one active viewer and 30-second streams with boot-aware reconnect. Structured access history defaults to 32 persistent immutable records (64/128 resource-gated), an independent zero-wait queue and ten-second NVS batches. Eight-record HTTP pages bound JSON peaks; time validity, IDs/outcomes, loss and pending saves are explicit. Manual OTA reuses BBB inactive-slot upload functions with project/chip/layout checks and explicit safe-output maintenance. A waiting reboot task is reserved before staging; failures delete it and resume safely, and success notifies it after response. See ADR-029 for measured C3 memory and remaining physical acceptance. The private installer packages both supported SoCs and checked boot headers; no board-specific build matrix or public deployment is introduced.

ADR-028 replaces relay-only templates with a runtime board description. Hardware owns board pin declarations and logical output wiring; Actions references logical outputs. The native adapter intersects the board declaration with SDK SoC capabilities and conservative reservations. It does not contain a SuperMini profile, infer exposed pins from an output request, or require per-board builds. Legacy profile migration preserves assigned pins/settings without guessing the complete board.
