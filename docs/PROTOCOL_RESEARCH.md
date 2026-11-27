# Protocol research plan

Status: independent implementation has not begun. Initial device scope is Keypad Touch only. No protocol constants, reference implementation or confidential captures are included. A/A2 pins, branch purposes and static crypto findings are in REFERENCE_ANALYSIS.md; reuse rights in PROVENANCE.md.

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

## Production blocker

The reference's native-compatible GCM behavior has short authentication data and nonce reuse. Changing a nonce on one side may break interoperability; accepting the same behavior without review does not establish sufficient security. Need demonstrated device/link protections or another evidence-backed compatible mechanism that meets the threat model. Maintainer approval alone cannot convert a known inadequate mechanism into a security guarantee. If adequate security cannot be demonstrated, production access-control release remains blocked. Research may continue without physical authorization outputs.

Before M3: maintainer confirms branch/capture authority, exact authorized hardware and source rights; approve research scope and evidence handling. The independent protocol implementation must not copy or mechanically reproduce the reference's code structure. No unlicensed fixtures/tests may be imported.
