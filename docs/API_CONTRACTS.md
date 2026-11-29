# Current V1 contracts

ADR-019/025/028/029 govern the live native prototype. These are application interfaces, not claims about manufacturer wire authenticity. Prior owner/session/worker proposals remain deferred in their component documents; they are not V1 requirements. Actual host/native/physical evidence is in IMPLEMENTATION_STATUS.md.

## Identity, verification and local decisions

Credential lookup is `(keypad, pairing_generation, method, device_reference)`, never reference alone. A normalized event has controller boot/sequence identity and original monotonic receipt time. Native transport emits it only after supported verification; it retains LIMITED_NATIVE through the private facade. Strict public policy admission remains AUTHENTICATED_FRESH-only. HTTP/MQTT cannot inject events or plans. Unknown, disabled, malformed, ambiguous or failed-verification inputs do not authorize actions.

Four associations/three BLE links share one policy and executor. C3 stores 64 credentials plus four source-scoped Lock assignments (68 rules); ESP32/default host stores 128 plus four (132). Both have 32 shared actions, four action IDs per assignment and eight logical outputs. Per-selector validation keeps the core action-plan bound at 128 independently of stored rule count. New observations grant no access; the 32-entry live observation cache evicts oldest records without deleting saved mappings.

Ingress must be no more than 2000 ms old at local admission, with no monotonic regression and the same configuration revision. Internally verified denials consume event identity, so later enabling cannot replay them. This is a local queue-age bound, not manufacturer replay protection or an end-to-end latency guarantee. Reference reuse within one pairing is not automatically detectable: revoke the keypad's local authorizations and explicitly revalidate its mappings after physical credential maintenance/reset.

GPIO executes before MQTT enqueue; matching rule priority/ID and configured action order remain deterministic. Same-event conflicting GPIO commands reject. Pulse retriggers do not extend an active pulse. Output/action enable flags are independent; disabling an output stops/releases its pin, while native filtering can retain unrelated enabled actions. Provider success reports driver acceptance, not measured relay operation. MQTT is online-only, QoS 0, non-retained and guarded by original age/revision; busy/expired/offline work drops. Queued or submitted-unconfirmed is not delivery or exactly-once execution.

## HTTP administration and bounds

Local HTTP uses optional default-off BBB authentication. When enabled, protected reads/writes require valid credentials. Writes validate origin/content type, bounded JSON and revisions; text is escaped. Password changes require matching confirmation. HTTP has no transport secrecy. General small JSON bodies are at most 511 bytes; access/legacy-settings JSON bodies must be below 8 KiB on C3 or 40 KiB on ESP32. These parsing bounds do not promise maximum populated restore capacity. JSON nesting is bounded to 16, sockets to four; the HTTP task has an 8192-byte stack and five-second socket timeouts.

| Route | Current behavior |
| --- | --- |
| `GET /api/access` | Streamed `{config,observations,status,available_gpio,available_input_gpio}`. Configuration is one stable snapshot; later telemetry may advance. Clients must retain `config.revision` for edits. |
| `GET /api/access/status` | Small revision/sequence/boot, usage/capacity, storage format/bounds/NVS space, heap/type-size and MQTT outcome counters. Values are observations, not certified capacity. |
| `GET /api/access/config` | Streamed schema-2 JSON configuration, without stored secrets. |
| `POST /api/access` | Current `revision` plus `output`, `delete_output`, `action`, `delete_action`, `credential`, `delete_credential`, `revoke_keypad`, `peripherals`, `template`, `delete_template`, `reset` or legacy JSON `restore`. Dependencies/conflicts reject; no event injection. |
| `GET /api/access/backup` | Streamed nonsecret compact access profile, download `access-configuration.skac`, maximum 24 KiB. |
| `POST /api/access/backup/validate` | Binary profile with `application/octet-stream`, `If-Match` revision and a 15-second read deadline; validates without changing configuration. |
| `POST /api/access/backup` | Same binary/revision contract; checks chip, device generations, pins and complete profile before recoverable persistence/application. Changed wiring disables affected grants for review. |
| `GET /api/settings/export`, `POST /api/settings/restore` | Schema-2 redacted settings file declares access/Wi-Fi/AP/MQTT/auth scopes; Touch is reference-only. Access restores directly after validation, while network/auth scopes are reviewed in normal forms with explicit Save and required password re-entry. No atomic multi-store clone. Direct schema-2 JSON access restore requires `restore_scope:"access"`; schema-1 compatibility remains. |
| `GET /api/history` | Eight newest-first records per page, optional `device` (12 hex MAC digits) and `offset`; response includes filtered `total`, `offset`, `next_offset` (0 means finished), retention/available options, loss/pending-save/storage status. |
| `POST /api/history` | `op:retention` selects 32/64/128 only within heap/storage budgets; `op:clear` clears all or the specified `keypad` MAC. |
| `GET /api/console/stream` | Fixed-code SSE, one viewer, boot identity/cursors, 48 RAM records and 30-second streams. Auth changes invalidate viewers. |
| `GET/POST /api/mqtt/config` | Redacted settings; omitted password retains the stored value; explicit empty clears it. Complete fields persist even when disabled, without starting a client; the legacy `{enabled:false}` request only disables. Optional verified TLS; no inbound action authorization. |
| `GET /api/system`, `POST /api/system/update` | Running slot/SDK state/layout/capacity; same-origin binary application upload checks chip/project/layout and SDK integrity. Reboot-task allocation precedes staging; errors abort/resume, success activates the inactive slot and notifies reboot. |

Outputs contain name/GPIO/polarity/mode/duration/enabled; actions contain stable ID/name/kind/logical output or nonsecret topic/payload/enabled. Credentials contain source/generation/method/reference/name/enabled/action IDs. Template schema 2 contains board name/target/exposed GPIO/reservations only. It cannot define outputs/actions/timing, self-declare a requested output pin exposed or bypass SoC reservations. Hardware and Actions remain separate.

## Configuration, history and recovery

The `config/access` NVS namespace stores a CRC-checked compact profile in two 2048-byte-chunk banks with an authoritative manifest. Stage/commit/readback precedes manifest replacement. A corrupt present manifest never falls back to legacy JSON. Startup can read old JSON without migrating it; writes are rejected during pending firmware verification. A later explicit save migrates after healthy boot. Previous hardware-only store source remains deferred, not a second runtime authority. Cross-store keypad removal is not one atomic transaction: access revocation precedes association-key/history cleanup, and failures require retry.

Reset clears local access mappings/actions/outputs while preserving Wi-Fi/admin/Touch association. Removing a keypad clears its source-scoped mappings, association and persistent history, preserves shared actions/outputs and other sources, and advances pairing generations across reassociation. Neither operation deletes physical keypad credentials/account membership or proves flash sanitization. No global erase occurs after storage errors.

History defaults to 32 records; 64/128 require heap and NVS headroom for access banks and replacement slots. A zero-wait queue feeds a separate worker, batching every ten seconds; explicit maintenance may flush, and sudden reset can lose the pending tail. Each immutable record stores source/generation, boot/sequence, normalized reference, label/action-name summary, up to four action IDs and per-action submission outcomes, decision, uptime and explicit wall-time validity. Unknown wall time is never presented as a date. V2 slots are 248 bytes; v1 232-byte slots remain readable with unknown action IDs/outcomes. HTTP pages hold eight records. No PIN/NFC contents, passwords, tokens, keys, confidential frames or MQTT payloads enter history. Record-count retention is not a measured flash-wear or power-cut guarantee.

## Guided association and network baseline

`GET /api/keypad` exposes four source-scoped keypad cards, generation/status/battery age, twelve normalized RAM diagnostic events, account busy/progress/error state and up to eight nearby account-matched candidates. `POST /api/keypad/account` accepts the entered account credentials (1–128 UTF-8 bytes), queues cloud work and wipes the password. Token/region remain ESP-only for at most ten idle minutes. Device-list responses are bounded to 32 KiB/32 devices; other cloud replies to 8 KiB. Returned account membership and nearby evidence are checked again by firmware before `POST /api/keypad/pair` accepts the selected `device_id`. No MAC typing or ownership/model checkbox is required. Progress reflects worker operations; GATT delivery alone is not pairing acceptance.

`POST /api/keypad/scan` rescans; logout clears the transient account session. `POST /api/keypad/remove` accepts `{device_id,generation}` and reports partial cleanup failure honestly. Wi-Fi/AP/auth routes retain BBB scan/select/rescan, settings/control, optional authentication and captive/handoff behavior. Secrets are write-only; omission preserves a stored password where supported, explicit empty means an intentionally open network. No route changes the development host's Wi-Fi/VPN.

## Deferred components

Protected-owner storage, grants/sessions and the KDF worker retain their documented internal boundaries in PROTECTED_STORAGE.md, AUTHENTICATION.md and AUTH_WORKER.md. They are not live V1 HTTP authentication or startup gates. Proposed factory/network reset semantics outside the current explicit routes are not implemented API promises.

Native access-profile invariants also apply to compact restore: credential IDs exclude the reserved Lock namespace; credential/Lock rule IDs must match the facade selector; MQTT references match action-table positions. Reject a CRC-valid profile when these invariants fail, preventing hidden grants or provider destinations different from those displayed. JSON and compact restore both require the exact current keypad/generation set.

## Optional hardware roles and reviewed settings restoration

`peripherals` contains `led_gpio`, `led_active_low`, `button_gpio`, `button_active_low`; `-1` removes an assignment. `POST /api/access` uses `op:peripherals`, those four fields and the original revision. GPIO capability/conflict/board validation is shared with relays. Omitted peripheral objects in old JSON default to unused pins; compact v1 already includes these fields. GPIO-only capabilities and input capabilities are listed separately; no board pin assumptions or strapping override.

Device settings imports are staged in browser memory, never applied on file selection. Each selected scope uses its existing validated/authenticated write route and reports success independently. A prepared or edited form cannot be overwritten by late settings reads. Wi-Fi/AP/MQTT passwords must be re-entered when the file requires them; imported enabled or renamed administrator identities require a new confirmed password, including renamed disabled accounts. Disabling ordinary authentication ignores hidden password drafts. Ordinary exports exclude all stored secrets; physical pairing/migration is not restored. A failed scope leaves other scopes untouched, and already saved scopes are not rolled back.
