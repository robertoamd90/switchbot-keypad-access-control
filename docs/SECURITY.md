# Preliminary security threat model

Status: accepted security invariants plus proposed mitigations. No full firmware security assessment or hardware validation has been completed. Implemented host-tested boundaries and remaining scope are recorded in IMPLEMENTATION_STATUS.md. This is not a certification. Production access-control release is blocked until the protocol's authenticity/replay basis is demonstrated and independently reviewed.

## Assets, actors and trust boundaries

Assets: physical access, relay safe state, pairing/session keys, admin/network credentials, credential-reference bindings, rule/config integrity, firmware trust and private access history. Actors include authorized users/admins, nearby radio attackers, untrusted LAN/MQTT peers, a malicious/compromised browser or update source, and someone with physical flash/debug/power access.

Boundaries: keypad → radio/transport → verified protocol → access_core → relay scheduler; browser/AP/LAN → admin authorization → validated config; config/NVS → in-memory policy; updater → boot chain; asynchronous MQTT/history/diagnostics. A physical keypad's recognition is an input, not proof that an arbitrary BLE sender is the keypad. A credential label is administrator-supplied and not an authenticated identity assertion by itself.

| Threat | Required invariant / proposed control | Evidence and gate |
| --- | --- | --- |
| Forged/modified BLE event | No physical action unless origin/integrity and semantics satisfy reviewed policy; no decrypt-only acceptance | CTR lacks authentication; focused GCM branch checks only 16 bits and reuses nonce across directions. M3 blocker, not solved by changing parser |
| Replay, duplicate, reconnect/reset | Bound session ownership/generation; reject stale data; one action per accepted internal event; fail closed on ambiguous freshness | Establish wire freshness guarantees and reset behavior on hardware; deduplication alone is not replay protection |
| Session/key misuse | CSPRNG and demonstrated key/nonce lifecycle; no silent cipher downgrade; key zeroization where practical | Same nonce request/reply in reference is a production concern; direction handling cannot be “fixed” unilaterally without interoperability evidence |
| Unauthorized pairing/unlink | Admin authorization, explicit limited ownership window, confirmed reset semantics | Cloud/account requirement, BLE authorization and device-side binding remain unverified for SKAC |
| Credential confidentiality/slot reuse | Store normalized refs only; bind to keypad pairing generation, invalidate mappings on reset/replacement; no real PIN/biometric/NFC secrets | Determine slot stability/reuse before M4; unknown references default deny |
| Web/LAN attacker | Mandatory admin ownership/auth, reviewed encrypted transport, request origin/CSRF defenses, size/rate limits; safe browser escaping | BBB optional Basic/SHA-256 model is insufficient as SKAC default. M1 admin bootstrap/transport ADR required |
| Malicious configuration/restore | Validate full schema and target; optimistic revision control; protect secrets; no automatic unsafe GPIO migration | Test interrupted writes, partial restore and malicious templates before M2/M6 |
| Malformed input / exhaustion | Bounded frames, queues, sessions, SSE clients, HTTP bodies and retries; no access-task network/flash waits | Fuzz parsers and measure under concurrent load. Throttling also creates denial-of-service risk |
| Compromised broker/network outage | MQTT output only, bounded best-effort queue, no remote actuation input by default | Test all outages independently and together; no broker acknowledgment on GPIO path |
| Firmware substitution/downgrade | Admin-authorized updates, trusted authenticity verification, compatibility checks and rollback policy | Hashes alone do not authenticate publisher; signed firmware trust policy required before production |
| Flash extraction/debug/physical tamper | Protected storage, per-device keys; consider flash encryption, Secure Boot and debug controls | Physical relay bypass is outside software control; hardware revision and eFuse workflow need review |
| Brownout/reset/boot glitch | External inactive bias, validated pin policy, no replay of pending actions, safe output initialization | Scope measurement on actual relay hardware including ROM/bootloader interval before compatibility claim |
| History tampering/privacy | Restricted access, bounded retention/redaction, no claim of tamper-proof audit | Best-effort ring may lose records on overflow/power loss; document loss/time quality |

## Mandatory software behavior

Default deny unknown/invalid/ambiguous/unauthenticated events. Keep learning separate from enabling credentials/rules. All admin writes, reset, restore, association and update operations require authorization. No stored secrets or password verifier in ordinary exports/API responses. A failed auth/config/secrets subsystem must not expose admin access or authorize outputs. Diagnostics use redacted error classes/counters; never passwords, tokens, keys, PIN values, sensitive credential data or confidential protocol frames.

Use bounded independent queues for MQTT/history/diagnostics. Record rejection and overflow counts without logging secret frames. Do not relax crypto verification to pass a demo. No unvalidated physical outputs on a production system. Production support claims need named model/firmware, evidence provenance and negative tests.

## Storage, firmware and physical hardening

Mandatory production outcomes: protected persistent secrets; authenticated admin access and updates; validated recoverable config; defined safe reset and output behavior. Proposed design uses encrypted NVS with per-device key protection, but NVS encryption alone is not proof against physical extraction if its keys are unprotected. Evaluate flash encryption together with the boot trust chain. Auth verifier should use a salted reviewed KDF with measured cost, rather than inheriting BBB's unsalted SHA-256. LAN transport/ownership UX must be resolved before exposed admin functionality.

Secure Boot, flash encryption release mode, anti-rollback policy and debug/download restrictions are deployment-profile decisions pending SoC/revision and recovery design. They are strongly recommended for physical-threat deployments; no security eFuses will be programmed automatically by generic browser installation. Production claims covering flash extraction/untrusted firmware require an approved provisioned profile; a generic development image cannot imply those guarantees. Signing keys stay outside source/build artifacts and ordinary CI secrets exposure paths. OTA signature verification and trust-anchor lifecycle need review even where hardware Secure Boot is optional.

Espressif describes Secure Boot for authenticated execution, flash encryption for flash confidentiality and target-specific debug/download constraints in its [ESP-IDF 6.0 security overview](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32/security/security.html). Features differ by target/revision and may restrict recovery; validate a reversible lab workflow before irreversible provisioning. Final production profile classification is an open ADR, not implemented security.

## Release gates and reporting

M3 production gate: evidence-backed acceptable authenticity/integrity/freshness, actual primitive vectors, negative tests and authorized hardware observations; maintainer plus security review. Known truncated-tag/nonce-reuse concerns must not be accepted merely because interoperability succeeds. If adequate guarantees cannot be shown, keep production relay authorization blocked; research can continue on isolated synthetic outputs with explicit approval.

M8 gate adds licensing clearance, admin/storage/update review, reset/recovery, outage/power/long-run evidence and documented residual risks. Public releases/visibility still require separate maintainer authorization.

No public vulnerability reporting service is established while this repository is private. Avoid posting secrets, traces or exploit-sensitive details in public issues. Maintainer must establish a private reporting channel before public distribution; SECURITY.md does not claim one already exists.

Initial owner persistence now rejects unprotected native flash and uses explicitly opened encrypted NVS with existing protected keys (ADR-016/PROTECTED_STORAGE.md). No keys/eFuses are generated, no plaintext fallback or automatic claiming exists. Host corruption/failure fixtures do not establish native encryption, physical integrity or rollback resistance; XTS and CRC are not authenticated storage. Password changes must coordinate durable state and session revocation in the future authorized facade. All other sensitive schemas and secure provisioning remain open.

Owner updates now have an internal revoke-before-write coordinator (ADR-017): fresh authorization at commit, private durable revision, candidate wiping and closed ambiguous failures. Its synthetic failure tests do not prove physical crash behavior. The future worker/facade must bind staged candidate records to their initiating session and enforce a fresh HTTPS/CSRF commit exchange; accepting client-supplied verifier records or long-lived copied grants is prohibited.
