# Architecture — current V1

SKAC is a native ESP-IDF appliance with local authorization and output control. ADR-019 establishes the practical BBB baseline and ADR-033 defines the configuration domains. The [recovery plan](history/V1_RECOVERY_PLAN.md) records reuse and disposition decisions. See [implementation status](IMPLEMENTATION_STATUS.md) for evidence and the [roadmap](ROADMAP.md) for beta acceptance.

## Runtime composition

| Component | Responsibility |
| --- | --- |
| BBB-derived Wi-Fi, AP and web services | Provisioning, scan and recovery, per-service settings, local HTTP, optional administration and the embedded UI. The Wi-Fi worker runs scans and starts SNTP when the station connects. |
| Independent Touch manager and protocol core | BLE discovery and association, available native verification, per-peer sessions and nonsecret device/diagnostic snapshots. Runtime GATT handling does not call the account service. |
| Access manager and executor | Shared configuration, credential/rule lookup and local output ownership. Runtime GPIO validation uses the declared board template and native SoC capabilities and reservations. |
| MQTT, history and diagnostics | Optional publication, asynchronous batched persistent history and a redacted volatile code ring/SSE viewer. Each has bounded resources. |
| OTA and installation | Compatible application updates use the inactive slot. The local browser installer uses full-install parts by chip and layout. See [delivery instructions](DEVELOPMENT.md). |

The first-use path is AP → local HTTP → Wi-Fi → account-matched Touch association. Optional administration starts disabled and can be enabled explicitly. Recovery starts the existing AP and preserves settings and authentication. Missing or unsafe GPIO configuration leaves outputs inactive. The protected owner store, static auth worker and transport hardening remain deferred research.

## Verification and multiple keypads

The independent protocol layer owns parsing, available GCM verification and session behavior. The private native admission path explicitly retains `LIMITED_NATIVE`. The strict public evaluator requires `AUTHENTICATED_FRESH`. Invalid, ambiguous and unknown inputs cannot authorize outputs. The two-second monotonic limit is a local freshness fence. See [security boundaries](SECURITY.md) for manufacturer-native limits.

A shared policy serves up to four stored associations and three links. Sessions, keys and pairing generations belong to individual devices. Local lookup uses keypad, generation, method and reference. The controller's sequence is independent of wire counters. Generation changes revoke only the affected source's mappings. Enhanced fingerprint references stay separate and can share actions explicitly.

Account login and pairing run in separate transient workers. The login worker has a 6,144 B stack and stages the account/list into unpublished manager state. The pairing worker has a 10,240 B stack. The wizard uses the bounded progress response during setup. The account token and communication key are transient. Active and candidate shared pairing keys stay in ordinary NVS and outside backup exports. An interrupted association can require recovery. [HTTP contracts and bounds](API_CONTRACTS.md)

## Local decisions and asynchronous work

The priority-6 local worker receives verified events via a bounded queue and ticks output deadlines on a 10 ms idle cadence. Ingress carries the original monotonic time and configuration revision. Old or revoked work is rejected. GPIO executes before MQTT is offered to its separate queue. Local authorization and GPIO are designed to operate without network, web clients or broker availability. Physical outage and timing evidence is tracked separately.

The executor and live settings share a mutex. Reads capture a stable profile into small serialization blocks while holding it, then send after unlocking. Edits use bounded compact snapshots and staged persistence. Dense edits can use a full candidate when it fits, with a fragmented fallback. Binary restore still needs one full private candidate. Network sends and NVS writes run outside the local mutex. See the [stability record](evidence/FIRMWARE_STABILITY.md) and [RAM audit](evidence/RAM_EFFICIENCY_AUDIT.md).

Resource model (ADR-040): capacities are fixed and statically stored, and full capacity is the design point. The local path never allocates heap. Services required by enabled features reserve their memory at boot. Heavy transient operations are serialized where they conflict, admitted with a memory check, and fail with a retryable error. The [resource plan](RESOURCE_PLAN.md) lists the stabilization increments and the acceptance criteria.

MQTT entries hold action reference, event identity, original receipt time and revision. The worker checks age and connectivity, then resolves the reference under its zero-wait edit gate and keeps the gate through synchronous client submission. It acquires the local mutex later to report the outcome. Validated MQTT-only Manual Test releases its own edit lease before executor submission. The worker remains responsible for revision and string lifetime checks. GPIO-only tests retain both locks while submitting. Publishing is online-only, QoS 0 and non-retained. History records queue admission, and submission to the client is unconfirmed. [MQTT investigation and regression](evidence/MQTT_RUNTIME_INVESTIGATION.md)

## Configuration authority and recovery

The board template describes the board. Outputs describe the connected devices. Actions define behavior and pulse timing. Keypads define local authorization. Template roles are optional. A compatible new board on the same target uses runtime GPIO configuration. See [Hardware](HARDWARE.md).

Access configuration is stored in two compact NVS banks with a CRC-checked manifest. Readback precedes authority change, and corrupt committed state does not silently fall back to legacy JSON. Legacy compatible profiles can migrate on an explicit save. The compact access backup and reviewed nonsecret device-settings flows preserve their scope boundaries. Touch removal revokes access before clearing its association and history. Cross-store interruption can require retry. [Persistence and API details](API_CONTRACTS.md#configuration-history-and-recovery)

The fixed-message SSE console, the recent Touch event list, the observation cache and persistent access history are separate stores. The console keeps compact code/timestamp/sequence entries and formats text on read. History snapshots labels and outcomes and may lose unflushed records on power loss. [Resource limits](API_CONTRACTS.md#resource-limits)

OTA reserves a reboot task before staging, checks image/project/chip/layout, pauses outputs and writes the inactive slot. A healthy local boot confirms the image without waiting for MQTT, Wi-Fi or internet. The current layout is `4m-dev-v2`. Publisher authentication and electrical behavior before application startup are outside those integrity and runtime checks.
