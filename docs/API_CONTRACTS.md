# Provisional contracts

Current scope: ADR-019/V1_RECOVERY_PLAN.md; advanced owner/session/store/worker sections are deferred component records, not V1 prerequisites. This document contains application contracts, not assertions about SwitchBot wire fields. The implemented pure policy subset and provider executor are documented in ACCESS_CORE.md and ACTION_EXECUTION.md; other contracts below remain proposed. M1–M5 must review sizes, serialization and ownership against measured resources. Do not generate public SDKs from this draft.

## Normalized event and credential model

An application event contains: schema_version; internal event_id `(boot_id, ingress_sequence)`; keypad_id; pairing_generation; session_generation; event_type (credential recognition or Lock, extensible); credential_method (PIN/fingerprint/NFC/none); nullable credential_ref; validation verdict with evidence class; monotonic receive time; nullable wall-clock time and time quality. Protocol IDs/timestamps exist only if verified. Event identity is internal and is not a substitute for wire freshness/authenticity.

Protocol security owns the verdict; callers cannot set an arbitrary `valid=true` to bypass it. Public/UI events are redacted projections, not objects accepted into access_core. Unknown/unsupported/ambiguous/unauthenticated verdicts go only to bounded diagnostics/history and cannot authorize actions. Accepted events are immutable; the dispatcher owns queue copies. Monotonic ingress sequence defines local processing order; device causal ordering remains unknown until proven.

Credential record: internal ID, keypad/pairing generation, method + device-provided reference, label, enabled flag, optional logical person ID and rule associations. Unique lookup key includes keypad, generation and method; never reference alone. Labels/person groupings are mutable metadata, not authenticity. Disable invalidates future decisions. Pairing reset invalidates all associated mappings and rules until explicitly reviewed. Deletion/replacement may reuse a slot; no automatic transfer of identity.

Learning session: admin-owned bounded duration, selected keypad, maximum one pending observation, explicit confirm/cancel. A validated recognized reference is proposed for naming; it is disabled and has no enabled rule by default. Learning never grants access. Whether existing authorized rules continue during learning must be explicit; proposed default pauses actuation for the learning session and requires visible admin confirmation. Timeout closes learning and discards pending data. No raw credentials are collected.

## Policy and actions

Process accepted event → resolve enabled credential (or separately authorized Lock policy) → immutable rule/config revision → deterministic ordered action plan. Unknown credentials deny. Lock has a distinct, explicit rule and is eligible only with a demonstrated security basis; it is not a wildcard credential. No time-based rules requiring wall-clock correctness in the initial engine.

Proposed semantics: one serialized event evaluation; matching enabled rules ordered by explicit priority then stable rule ID; actions within each rule ordered by configured index. One GPIO scheduler serializes commands in ingress/action order and owns all pin writes. Different outputs may remain active concurrently, with each pulse tracked by monotonic deadline. Reject contradictory same-event commands to the same output during config validation. Initial pulse retrigger default is ignore while active (no unbounded extension); another policy requires an explicit reviewed setting. Initial state changes are set-active/set-inactive, not ambiguous toggle. Restart never resumes a pending action. Queued actions for deleted/reconfigured outputs are cancelled with an outcome; config revision recheck must prevent stale pin writes.

GPIO failures record outcomes and do not undo already executed physical effects. Prevalidate/reserve capacity for each event's GPIO plan before its first write; if reservation fails, reject that GPIO plan rather than partially enqueue it. Once execution starts, report partial failure accurately; no rollback claim for a physical effect. MQTT failures never delay, cancel or roll back successful GPIO actions. The implemented executor dispatches the entire local GPIO phase before any MQTT enqueue, preserving relative order within each phase (ACTION_EXECUTION.md). MQTT runs asynchronously; record queued/dropped/published/failed separately. No implicit network retry of physical actions. MQTT messages should carry internal event IDs for consumer deduplication; QoS/retry policy is not exactly-once delivery.

## Proposed resource/timing budgets for validation

Initial test hypotheses, not measured limits: 1 associated keypad, 128 credential records, 32 rules, 4 actions per rule, 8 relay outputs, 16 pending access events, 32 queued MQTT messages capped at 512 bytes each, 2 SSE clients, 4 KiB administrative JSON bodies, 256 RAM history records and 64 diagnostic lines capped at 160 bytes. Every limit must be checked before allocation/enqueue; tune in M1–M6 with an ADR. Larger imports use a separate bounded streaming/staging design, not an unbounded body exception.

Proposed local deadline target: <=100 ms from receipt of a complete verifiable action message to GPIO scheduling under specified lab load; this excludes keypad recognition, BLE session completion and any required protocol poll/disconnect. Measure the latter separately. This is not a current guarantee and does not excuse an unbounded session delay. M3/M5 must set end-to-end and scheduler jitter bounds before acceptance. Queue full rejects new work, increments a counter and produces no new physical action; diagnostics/history may drop oldest records and mark sequence gaps. MQTT/history backlog must not consume access queue capacity.

## Administrative REST candidate

Implemented V1-A uses BBB-style `/api` routes: GET `/api/status`, `/api/wifi/config`; GET/POST `/api/auth/config`, `/api/wifi/connect`; GET `/` serves the embedded setup page. Other resources below remain proposals. When optional HTTP authentication is enabled, administration requests require valid credentials. It is off by default as in BBB; configuration/Wi-Fi do not require first-use account creation. Use authenticated local HTTP on a trusted LAN/AP. HTTP has no confidentiality. Authentication is optional and off by default; no custom USB ownership is required.

| Resource | Candidate operations | Safety boundary |
| --- | --- | --- |
| status/capabilities | GET | Redacted state, target/layout/features, truthful support and validation status |
| hardware/templates | GET; validate candidate; apply/import/export | Target/capability/conflict checks; explicit apply; no secret/raw pin test activation |
| keypad/provisioning | Start/status/cancel; authorized unlink | Limited ownership lifecycle, no account password response/storage |
| credentials/learning | CRUD refs; start/confirm/cancel | Auth required; new record disabled; no automatic authorization |
| rules/actions | CRUD + validate | Atomic config revision; deterministic conflicts rejected |
| wifi/mqtt | Read redacted status; update secrets as write-only | Expose only secret-present flags; no raw secret backup |
| history | Cursor-filtered GET | Authorized bounded page, retention/time-quality and loss markers |
| diagnostics/events | Authorized SSE | Client cap/backpressure, redaction, sequence cursor and gap marker |
| system/config | Redacted export; staged restore | Schema/target validation, secrets omitted, explicit missing-secret handling |
| system/update/reset | Begin/status/cancel where safe; explicit reset scope | Admin auth, compatibility/trust checks and destructive-operation confirmation |

Candidate errors: validation_error (field/reason), unauthorized, forbidden, conflict (revision/state), capacity_exceeded, unsupported, storage_error, temporarily_unavailable. No raw input echo or secrets. Use optimistic revision/ETag for updates, complete-candidate validation, bounded request timeouts, origin/CSRF controls and escaped UI labels. Secret writes are separate from ordinary configuration views; response redaction alone does not secure transport. SSE disconnection must not affect service.

## Configuration, reset and history

Snapshot includes schema_version, generation, target/layout compatibility and nonsecret hardware/keypad refs/credentials/rules/settings. Secret records separate. Stage/validate → persist recoverably → apply known revision; retain compatible recovery state. Atomicity across multiple NVS keys/namespaces cannot be assumed. Restore with omitted secrets leaves affected integrations disabled/pending re-entry rather than silently importing defaults. Unsafe GPIO migration never auto-applies. Configuration rollback across OTA must be compatible with the previous firmware schema.

Network reset clears Wi-Fi/MQTT secrets and leaves local association/rules intact only if local configuration validates. Keypad unlink removes its pairing secrets and invalidates mappings/actions. Factory reset disables outputs and clears ownership, association, secrets, refs, rules/history and hardware assignments, then returns to reviewed ownership provisioning. Define flash sanitization limitations separately; logical deletion is not proof of physical erasure. No automatic reset/erase on NVS failure.

History record: event ID, internal credential ID or unknown indicator, authorized label snapshot where appropriate, allow/deny reason, rule/config revision, action IDs/results, monotonic time, nullable wall-clock/time quality and loss marker. Default RAM capacity above implies record-count retention; persistent history and maximum age are pending measured storage/wear policy. Diagnostics and history are independent and best-effort, with no secrets and no blocking writes on the access task.

## Deferred optional protected-owner boundary

`skac_owner_store` is internal and must never be serialized as a REST or backup object. PROTECTED_STORAGE.md defines its 92-byte record, single-owner generation CAS, sensitive output lifetime, protection checks and ambiguous write-error reload requirement. Missing records never permit unauthenticated claiming; network/TLS/pairing secret schemas, ownership/reset and live auth/session coordination remain unimplemented.

`skac_owner_admin` now coordinates protected reload/replacement and auth revocation (AUTHENTICATION.md/ADR-017). Its candidate/grant/generation are internal, never client DTOs. Replacement requires a fresh CHANGE grant after expensive derivation, revokes before IO, wipes the candidate and keeps admin closed on ambiguous write/readback/CAS failure until trusted recovery. No HTTP password-change endpoint exists yet; any fresh HTTPS requirement in this deferred design is superseded for V1 by BBB-style optional local HTTP authentication. SKAC_DENIED was appended to internal result values for rejected commit authorization; existing numeric result values remain stable.

The native skac_auth_worker API accepts one internal salt/job/password transfer and returns one sensitive derived result. Only the admin owner calls submit/take; HTTP/access callbacks cannot bypass it. Admission spans queued/running/uncollected states and survives timeout/disconnect. No cancellation/reset, client-chosen metadata or direct session minting is provided. AUTH_WORKER.md specifies cleanup/error ownership and native validation limits.

V1-A actual bounds: 512-byte request buffer (511 content bytes maximum), JSON nesting limit 16, four HTTP sockets, 8192-byte server task stack and five-second socket timeouts. Current route count is six; optional authentication defaults off. Password writes require matching password_confirmation before persistence. Wi-Fi works independently of optional authentication; existing malformed auth never reopens setup. HTTP Basic/provisioning rely on trusted local networks, not transport secrecy. The live prototype has no user-settable event verification or output execution endpoint. Wi-Fi save reports persistence errors. AP and admin backups expose presence flags, never stored passwords or hashes.


### Touch diagnostic prototype additions (provisional)

`GET /api/keypad` returns BLE ready/paired/connected/scanning state, rejection count, at most eight nearby family candidates (address/RSSI/available battery) and twelve RAM-only normalized events (id, method, raw reference, monotonic uptime, native-prefix verification label). No keys, nonce, wire/plaintext frames or account data. Family discovery cannot distinguish Touch from non-Touch; physical model confirmation remains required. `POST /api/keypad/scan` with `{}` starts a bounded five-second active scan and returns immediately; it does not pair/change nearby devices. Both follow optional/default-off configured administration and existing same-origin JSON checks. No physical action is implemented by these routes.


`POST /api/keypad/pair` accepts `address`, `email`, `password` and boolean `confirmed_touch=true`, within the existing 511-byte JSON-body cap. The selected address must be in the last bounded scan; the device requires a station IP and no active scan/connection/pairing worker. Immediate `{ok:true}` means queued only. `GET /api/keypad` adds `pairing`, `pair_status`, `storage_error` and pairing `generation`. The worker stores neither account credential nor token; communication key is transient, shared-key records private ordinary NVS. Model/ownership confirmation is a user assertion because advertisements cannot distinguish Touch. No actual device acceptance is claimed from GATT acknowledgements.

BBB handoff: `GET /wifi-handoff` serves the embedded licensed page. Successful `POST /api/wifi/connect` includes `handoff:true` when temporary AP handoff is armed; UI navigates to the handoff page, polls status `ip` and displays a target LAN link. `POST /api/ap/handoff/complete` accepts JSON `{}` with the same origin/auth policy and closes the temporary AP. The browser/user switches networks manually; no host network configuration is changed by tooling. Leaving Wi-Fi password absent preserves a stored password for the same SSID; explicit empty string configures an open network. UI requires explicit Open network selection for that behavior.
