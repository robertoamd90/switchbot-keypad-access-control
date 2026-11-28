# Architecture — current V1

Accepted direction: KISS, BBB-based native ESP-IDF, standalone and board-agnostic. ADR-019 supersedes the advanced administration prerequisites; V1_RECOVERY_PLAN.md is the current reuse/disposition inventory. No firmware changes are made by this documentation correction.

## Small practical composition

| Area | Implementation direction |
| --- | --- |
| Wi-Fi/AP | Adapt BBB wifi_manager, its provisioning/handoff/recovery UI and NVS helpers; remove hard BLE scanning stop/start and board-button coupling |
| Local administration | Adapt BBB web_manager/index.html/auth_manager over HTTP, retaining useful handlers/layout; remove BBB button-device routes, board assumptions and secret exports; optional BBB authentication, off by default |
| Touch interoperability | Independent ESP-IDF BLE/protocol code from documented fork/GCM research facts; transport/parsing/verification separate from local actions, without a generic protocol framework |
| Configuration/hardware | Retain existing skac_config/skac_store and skac_hardware where useful; adapt BBB per-component settings persistence for Wi-Fi/admin/MQTT; ordinary NVS permitted |
| Local access | Integrate existing skac_access registry/planner and skac_executor; one local output owner, runtime validated pins, unknown credentials denied |
| Optional outputs/observability | Adapt BBB mqtt_manager and SSE handlers; retain audited skac_console; add a small bounded access-history store |
| Delivery | Adapt BBB OTA/installer/package tooling later; replace board identities with SoC/layout compatibility |

No mandatory custom owner service, certificate subsystem, entropy framework or encrypted-owner store. Existing advanced auth/store code is retained as deferred material, not a runtime prerequisite. No new abstraction layer without an immediate requirement. Keep the current SDK pin; no dependency upgrade is needed for recovery.

## First use and failures

Flash → configuration AP → local HTTP setup → administrator/Wi-Fi settings → Touch association/events. Configuration and Wi-Fi are available without an account by default. A visible optional-auth switch follows BBB; enabling it requires confirmed credentials, and subsequent requests are checked until explicitly disabled. Recovery AP does not erase ownership/settings after a storage error. AP credential defaults and recovery details need a small BBB adaptation decision, not a custom USB trust protocol. Document trusted-network assumptions and HTTP interception risks.

Missing/unconfirmed hardware configuration leaves outputs disabled while AP/web diagnostics remain available. Provisioning must not depend on advanced security fuses or encryption keys. The V1-A composition now starts BBB auth, Wi-Fi/AP and HTTP without the old protected-store/worker/primitive-KAT gates. Advanced component sources/history remain retained outside the live V1 startup path.

BLE delivers normalized events to local credential/rule processing and GPIO execution; MQTT/history/UI observe through bounded work. Network loss or AP activation must not stop Touch handling. In particular, remove BBB wifi_manager's direct ble_access_scan_stop/start calls instead of reproducing their coupling. Do not hold network/storage locks during local access or sleep for relay pulses.

## Verification boundary

Implement the existing wire protocol and available GCM checks correctly. Keep verification outcomes/evidence separate from application actions. The current skac_access boundary accepts only AUTHENTICATED_FRESH and rejects LIMITED_NATIVE; this will need a focused adapter/policy decision for correctly verified device-native events before relay integration. Do not silently relabel limited assurance as stronger proof. Diagnostic method/reference display on authorized isolated hardware can proceed first; malformed/failed checks never authorize outputs. No manufacturer protocol redesign is planned.

Hardware identity is SoC plus genuine flash/layout constraints, with pins as runtime data. Current 4m-dev-v2 is an existing development layout, not a mandatory encrypted-production profile; layout simplification/compatibility is decided with the next code increment, without silently migrating devices. Hardware safety and actual supported boards still require measurements.


## Current diagnostic composition (ADR-022)

The live composition starts reused BBB Wi-Fi/auth/web and independent native `touch_manager`. Pure bounded `skac_touch` owns runtime decode/verification/session replies, with no HTTP/NVS/GPIO dependencies. The native adapter owns up to four associations and three concurrent BLE links, independent per-peer key/nonce/session/timeout state, active discovery (eight candidates), and twelve source-labelled normalized RAM records; a separate transient 10 KiB-stack provisioning worker owns TLS/cloud/NimBLE-central work. HTTP only queues explicit association requests and snapshots nonsecret state. Runtime GATT never calls the account/cloud code. Account token/communication key are transient; active/candidate shared keys and mapping generation use versioned ordinary NVS. Interrupted association is reported uncertain and may need retry. Library crypto/transport/actual keypad behavior have separate validation evidence in IMPLEMENTATION_STATUS.md. Existing registry/planner/executor integration follows physical diagnostic proof; no output is connected yet.


ADR-023 restores the actual BBB front-end interaction baseline. HTTP keeps network scan/AP helpers and captive-portal redirection from BBB; cloud account/list work stays in the bounded native setup worker. The independently authored wizard retains only a ten-minute RAM account token on the ESP, uses account names plus visible model/family/MAC, and pairs only an account-matched nearby candidate. Runtime GCM/event ownership is unchanged. No scope removal, UI framework or advanced ownership system is introduced.

## Multiple keypads (ADR-024)

A small fixed registry replaces singleton transport state; this is not a new device framework. Persist a versioned private NVS table, loading the earlier single-pair record only when the new table is absent. Corrupt new-format data does not resurrect old associations. Pairing generations advance per device; provisioning one cannot replace another's key. JSON exports contain names/MAC, status, generations and battery snapshots/age, never keys. CRC detects corruption, not malicious modification of ordinary NVS. No Wi-Fi settings are erased. Capacity is four associations/three simultaneous links, subject to physical validation.

One bounded access policy serves all registered keypads, avoiding a ~13 KiB policy copy per device. Lookup remains `(keypad, pairing_generation, method, reference)`. Lock rules explicitly name keypad/generation. A per-device binding update removes only that device's credential/rule mappings, preserving other devices/shared actions. Dispatcher sequence and monotonic time are controller-global, not wire counters; do not directly feed independent device counters into the existing global high-water check. Current native diagnostic output is still not wired to relays.

Enhanced fingerprint IDs remain independent references; both may deliberately select the same action. Optional person metadata is not necessary. Scheduled bounded discovery refreshes advertised battery while links are idle; unavailable/cached readings are labelled honestly. A second physical Touch is required to validate concurrent/interleaved behavior, not to continue independent local registry/UI work.
