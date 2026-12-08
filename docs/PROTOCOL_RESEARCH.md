# Protocol research plan

Status: implemented independently in `components/touch_manager`; guided association and credential events are verified on the ESP32 and ESP32-C3 bench boards with one Keypad Touch (see [implementation status](IMPLEMENTATION_STATUS.md)). No reference implementation or confidential captures are imported. A/A2 pins, branch purposes and static crypto findings are in history/REFERENCE_ANALYSIS.md; reuse rights in PROVENANCE.md. Public wire constants are interoperability facts, distinct from implementation expression.

## Touch diagnostic wire facts and independent design

Provisional research reference: maintainer fork `87470f81156fb85c347efa10d7f79adde7ea5ffd`, focused GCM candidate, **not confirmed authoritative**. Inspected paths: `gcm_session.cpp`, `lock_session.cpp`, `keypad_advert.cpp`, `keypad_pairer.cpp`, `cloud_client.cpp`, `switchbot_keypad_bridge.cpp`. Facts below describe that pinned source's protocol observations, not SKAC hardware results. No source, tests, class hierarchy or assets are imported/transliterated.

- GATT service `cba20d00-224d-11e6-9fb8-0002a5d5c51b`, request write characteristic `cba20002-224d-11e6-9fb8-0002a5d5c51b`, response notify characteristic `cba20003-224d-11e6-9fb8-0002a5d5c51b`.
- Discovery service data UUID `0xFD3D` (legacy `0x0D00`), first service byte low seven bits `0x79`. This identifies the shared Keypad/Touch family, **cannot prove Touch hardware**. Active scan catches scan responses. Battery is service byte 2 low seven bits if present and <=100. Vision variants are excluded.
- Runtime opening `57 00 00 00 0f 21 03 88`; reply 20 bytes: `01 00 01 00`, fresh nonce 12 bytes, four zero bytes. AES128 key, empty AAD; request header `57 88 <two tag bytes>`, eight encrypted action bytes or four poll bytes. Replies use header `01 88 <two tag bytes>`. Nonce is advanced big-endian after the response, with the manufacturer's same-nonce request/reply behavior retained and disclosed.
- Action plaintext prefix `0f 4e 01 03`; method byte 4 values PIN=4/NFC=8/fingerprint=12, marker byte 5=`80`, raw reference byte 6, byte 7 semantics unresolved. Lock has four zero bytes after the prefix. Poll prefix `0f 4f 81`; last byte semantics unresolved. Do not assign identity stability or extra semantics to unresolved fields.
- Action response data `9e a4 7f 7f 00` (unlock), lock first byte `96` or `86` according to logical state. State data `94 08 86 56 00 00 00 00 40 09 05 00 00 00`; lock first byte `86`, bytes 8/9/10=`00 7c 08`. These are representative mechanical telemetry bytes in the reference observations, **not measured door position**. Diagnostic SKAC starts with unknown/unlocked logical state and responds `96` for a first Lock.
- Reference advertiser uses manufacturer bytes `27 09 00 10 a5 b8 00 00 00`; this is distinct from discovery company ID `0969`. BLE prefix `B0:E9:FE` is used for lock impersonation. SKAC changes the BLE interface address only; Wi-Fi MAC remains unchanged.

SKAC's independently designed bounded C context is owned by one native connection, with a 15-second deadline and eight-poll budget (SKAC choices, not protocol requirements), immediate verified diagnostic event display and one last-request response cache. It has no relay/MQTT dependency. Rejection clears key/session state and releases no event; duplicate retries release no second event. Disconnect clears transient state. This does not establish cross-boot replay protection. Raw reference is preserved without upstream display-offset heuristics.

The narrow crypto adapter computes a full tag using the exact pinned library, checks the two-byte native prefix in constant time and releases plaintext only on a match. PSA's public AEAD policy does not support that native two-byte tag; a localized pinned private GCM API is used, with no authored cipher primitive. Upstream licensed GCM self-tests execute externally; new SKAC cases are independently authored synthetic data. Invalid tags never fall back to CTR. Correct native verification provides only the protocol's limited 16-bit evidence, not `AUTHENTICATED_FRESH` or physical-action permission.

Provisioning is separate from runtime: reference observations use SwitchBot account HTTPS to obtain a communication key, then a manufacturer CTR-based provisioning exchange to install a random shared key and BLE target MAC. That provisioning mode is not a fallback for failed runtime GCM checks. Account password/token must remain transient; HTTPS client certificate verification is required, independent of the optional local HTTP administration design. Detailed provisioning integration is pending; no claim of cloud-free first setup.

## Evidence classification

Static source observation is verified only as a property of the pinned reference code. Upstream hardware reports remain reported observations until reproduced on authorized SKAC test hardware. A working pairing is not proof of authenticity, a mock-crypto test is not AES validation, and a response from a physical lock acting as server does not prove keypad-client behavior in every direction. Historical investigation notes can conflict with later branch observations; preserve chronology and do not merge assumptions silently.

Focused GCM research branch: checks a two-byte tag prefix, caches an exact duplicate and bounds session/poll completion; uses one key/nonce for request and reply, then advances nonce. Separate decrypt-only helper exists. The wire tag limit and nonce reuse prevent claiming full GCM guarantees. CTR is not an authenticated fallback. No production reference branch is selected and no silent downgrade is acceptable.

## Work packages and required evidence

| Area | Research question / output | Gate |
| --- | --- | --- |
| Device identity | Exact Touch model, keypad firmware, BLE identity/address requirements and authorized ownership | Named lab hardware record before M3 |
| Provisioning | Account/cloud requirement, association authorization, stored secrets, key generation/distribution, provisioning cipher mode | Redacted state diagram; no stored account password; do not promise cloud-free setup |
| BLE roles | Runtime GATT server/advertising versus provisioning client, MTU/framing, disconnect/reconnect and concurrent Wi-Fi | Independent transport spike on ESP32/C3; no production actions |
| Pairing lifecycle | Unlink/reset, key rotation, multiple associations, interrupted setup and ownership recovery | Authorized reset matrix, secrets invalidation and pairing generation |
| Session lifecycle | Opening/closing, key/nonce ownership and direction binding, timeout, retries, reconnect, reset and overflow | Fact notebook referencing observations; unknowns block acceptance |
| Authentication | Which bytes are authenticated, tag truncation, header/AAD binding, link-level authentication availability | Cryptographic review; never infer from successful decryption |
| Replay/duplicate | Freshness across retries, reordered messages, reconnect, reboot and power loss | Negative fixtures and measured device behavior; dedup != authenticity |
| Events | Credential method/reference representation, Lock semantics, battery availability and semantic ambiguity | Supported/unsupported matrix; no guessed fields |
| Identity stability | Slot reuse after delete/re-enroll, replacement, account reset or re-pair | Invalidate mappings conservatively until stability proven |
| Error/resource behavior | Partial/oversized frames, wrong slot/device/key, unavailable storage, rapid retries | Bounded fail-closed handling and no action side effects |

## Authorized observation workflow

Use an isolated keypad owned/authorized by the maintainer and dummy action sinks. Record hardware/firmware identities, role/direction, prerequisites, reference SHA and tool version. Keep raw sensitive material encrypted outside Git with restricted access and a retention plan. Repository notes contain only redacted derived facts, test rationale, synthetic fixtures with known ownership/license and nonsecret outcomes. Do not enable ordinary raw BLE logging. A compatible genuine lock/capture may be needed; do not assume its availability or authorize commands on a live lock.

Document independent state models before implementation, with each transition marked observed, inferred or unknown. Establish actual primitive known-answer tests using authorized public vectors independently from session-policy tests. Add mutations, wrong-key/tag/slot, nonce reset/wrap, missing/duplicate/out-of-order polls, stale session/reconnect/reboot, rate limits and exactly-once output tests. Expected failures must reach a dummy sink with zero access actions.

## Development scope and deployment limits (ADR-019)

Use the maintainer fork/GCM research as the primary technical reference. No authoritative branch has been confirmed; existing comparisons remain available and the focused branch is a documented candidate, not silently promoted to production authority. Implement independent association/event handling and available verification on authorized isolated hardware with diagnostic sinks. Do not repeat known intrinsic tag/nonce research without new evidence, redesign the wire protocol or require the manufacturer to change it.

Document native verification guarantees/limits separately from SKAC implementation bugs and deployment risk. Invalid checks, unsupported or ambiguous events do not authorize actions; no insecure fallback. Current AUTHENTICATED_FRESH-only application admission needs an explicit adapter decision before relays, but does not block diagnostic method/reference display. Production residual-risk/support decisions are separate; do not claim full authentication/replay guarantees the physical protocol cannot provide.

Exact authorized Touch hardware/firmware and captures are needed for physical proof, and rights are needed for any copied expression/tests/assets. Missing branch authority is a scoped reference uncertainty, not a stop on AP/web or independent interoperability fact work. No raw sensitive material or unlicensed code is imported by this documentation review.


### Implemented provisioning facts (physical verification pending)

The independently authored worker uses these additional pinned observations: account login POST `/account/api/v1/user/login` at `account.api.switchbot.net`, with public app client ID `5nnwmhmsa9xxskm14hd85lm9bm`, `username`, `password`, `grantType=password`, empty `verifyCode`; success envelope `statusCode=100`, `body.access_token`. POST `/account/api/v1/user/userinfo` yields `body.botRegion`; communication POST at `wonderlabs.<region>.api.switchbot.net/wonder/keys/v1/communicate` uses `device_mac` (uppercase compact address), `keyType=user`, and returns `body.communicationKey.keyId` (hex byte) / `key` (AES128 hex). The token is sent in the `authorization` header as observed. SKAC bounds region to lower-case letters, enforces TLS verification/no redirects, limits each response to 8 KiB and never reports raw server bodies. No real account API validation has occurred. MFA/account API changes may require a supported workflow extension; do not bypass them.

Provisioning GATT opening uses the communication-key slot and returns a 16-byte CTR IV after a four-byte response header. Requests carry `57 <slot> <IV[0]> <IV[1]>` followed by AES-CTR payload, using the provided IV per observed command behavior. Touch command data: enter `0f 52 01 07 00`; prepare `06 03`; open shared slot `0f 20 03 88 69`; write key halves `0f 20 04 88 <half-index> <8 key bytes>`; target `06 01 88 <6 BLE MAC bytes, most significant first>`; finalize `0f 52 02 02 10 ff 05 06 00 08 09 04 05 07`, then `0f 53 01 06`. These bytes/ordering are interoperability facts; no reference task/classes/implementation structure is imported. PSA implements CTR solely for this manufacturer provisioning exchange, never as runtime verification fallback.

Native central callbacks are scoped to one worker generation; timeouts invalidate late callbacks. GATT writes must succeed. Notification waits are bounded but some commands may not notify; an accepted GATT write does **not** prove the keypad accepted its contents. UI reports configuration sent/awaiting real credential verification, not successful pairing proof. New random shared key and a monotonically increasing mapping generation are stored as a pending candidate before modifying the keypad; only completed writes promote the active record. Candidate records are never active on boot. Interrupted physical writes/final local save can leave association uncertain and require retry or authorized keypad recovery. Ordinary NVS is not encrypted physical protection. Account credentials/token/communication key remain transient; no account password or raw frames enter storage/history/logs. Native provisioning/TLS/real account and credential lifecycle tests remain pending.


Current setup workflow (ADR-023): independent account login/list is a separate step. Device-list POST `/wonder/device/v3/getdevice` uses `required_type=All`; `body.Items` entries provide `device_mac` and `device_name`. The manager matches account addresses to live shared-family advertisements, displays friendly names and secondary MAC, and fetches a communication key only for the selected eligible device. The RAM-only token expires after ten minutes or explicit cancel/finish/logout; account password is cleared after login. This changes the earlier one-form prototype, not the wire protocol. Workflow observations from pinned pairing_ui are used as facts; its unlicensed expression/assets are not reused.


HTTP transport correction: ESP-IDF 76f5dedd9950a3012fee8fb7d5586df21fc67802 `components/esp_http_client/esp_http_client.c`, functions `esp_http_client_fetch_headers`, `esp_http_client_is_complete_data_received` and `esp_http_client_read`, separates transport/parser completion from unread cached body. Always drain application reads before treating a response as consumed. The profile request remains on account.api.switchbot.net; regional device/key requests only occur after a usable profile region. No real account body/token was captured for this fix.


### Enhanced-fingerprint observation

Live normalized history showed three distinct fingerprint references for two physical fingers; the maintainer confirmed enhanced enrollment for one finger. Event sequence IDs were separate from those references. Both pinned bridge branches read the same credential byte; their display offset does not merge adjacent IDs. Do not archive raw frames, keys or identifiable access records in Git.

Additional primary research: MyrikLD/opensb at `82febe1d71b8aaf646337a823bc46e7c07b6a7c0`, README and keypad device/frame documentation, reports enhanced enrollment uses a separate slot and its known BLE interface cannot retrieve the pairing relationship. This is a third-party interoperability finding, not proof that all firmware lacks internal metadata. SwitchBot's official fingerprint-capacity help confirms an enhanced-enrollment feature. No additional cloud/app credential metadata integration is planned (maintainer decision). No source/tests/assets imported; no adjacent-number alias rule added. Keep raw references distinct. The administrator can manually assign both IDs to the same action; existing optional `identity_id` is not required. Never infer person equality from neighboring slots.
