# V1 security boundaries and limitations

Current maintainer scope (ADR-019), replacing the earlier mandatory HTTPS/USB/encrypted-owner prerequisites. This is not a certification. Actual tests remain in IMPLEMENTATION_STATUS.md; no physical compatibility or security guarantee follows from compilation.

## Local administration

V1 uses local HTTP on a trusted LAN or configuration AP, with BBB-style optional authentication disabled by default. HTTP provides no transport confidentiality or server identity assurance. Basic authentication, entered passwords, cookies and settings traffic can be observed/modified by an attacker on that network. Do not expose the interface directly to the internet, configure port forwarding or claim HTTPS-equivalent protection. Use network isolation/access controls appropriate to deployment.

Authentication is an explicit user choice, not a prerequisite to configuration. With authentication off, peers on the trusted LAN/AP can administer the device; disclose this state clearly. When the user enables it, require valid credentials and protect changes including disabling it. New password values require matching confirmation in the browser and firmware before saving; provide show-password controls. Do not force a first-use account or gate Wi-Fi on it. Reuse its request authentication/configuration handling with practical validation, origin/CSRF defenses and rate/body bounds. Never return stored passwords, hashes/verifiers, pairing keys, tokens or confidential protocol data through logs, normal APIs or ordinary exports. Initial credential entry necessarily travels over the documented local HTTP trust boundary. Do not present an unsalted stored hash as strong protection against flash extraction.

Ordinary NVS is permitted for V1 credentials/settings with physical-access risk documented. Missing/corrupt configured state must not silently erase or reopen existing administration. Preserve useful recoverable config behavior; do not inherit global erase-on-error. HTTPS/certificates, custom USB ownership, encrypted NVS, Secure Boot, eFuse/debug/anti-rollback provisioning and a new entropy framework are optional future hardening, not AP/web/protocol development gates.

## Protocol interoperability versus intrinsic limitations

Correctly implement the manufacturer's existing protocol and every supported cryptographic check independently. Invalid tags, malformed/unknown/ambiguous events and unsupported modes must not authorize actions. No decrypt-only authentication claim, verification downgrade or insecure fallback. The fork/GCM research is the primary technical reference; authoritative branch remains unconfirmed.

Pinned research documents a short GCM tag and request/reply nonce reuse. These are observed reference/protocol concerns requiring accurate qualification, not defects SKAC can repair by unilaterally changing the wire protocol. Separate intrinsic behavior from SKAC bugs (bad checks, logs, parsing, replay handling), and deployment risks. Do not repeat the same investigation without new evidence or block authorized isolated association/event testing while awaiting an ideal protocol. Production residual-risk review remains separate and cannot manufacture cryptographic guarantees the device does not provide.

Use named authorized isolated hardware and synthetic/authorized fixtures; diagnostic sinks first. Keep raw sensitive captures outside Git and ordinary logs. A correctly implemented available check is not a claim of full replay protection. The application adapter must explicitly represent native verification assurance instead of pretending a short native check proves AUTHENTICATED_FRESH.

## Local outputs and operational safety

Unknown credentials deny; learning does not grant access. Validate runtime pins and keep outputs inactive/unassigned at first boot. Electrical behavior before firmware, relay drivers and physical bypass cannot be guaranteed by software. Local decisions must not wait for Wi-Fi/MQTT/HTTP/logging/flash. Bounded queues, duplicate handling and malformed-input rejection remain useful V1 protections.

Admin reset/unlink/restore/OTA require authorization; updates need compatibility/corruption checks and explicit recovery behavior. Do not add a new signing/key-provisioning platform ahead of the prototype; advanced update/boot trust can be evaluated separately with the release scope. No production deployment or public release is authorized. Establish a private vulnerability-reporting channel before public distribution.


### Diagnostic association implementation limits

The local optional-auth HTTP page forwards explicitly entered account data over the trusted configuration network; it does not provide confidentiality. Device-to-manufacturer requests use HTTPS certificate-bundle verification, bounded responses/timeouts and no redirects. Account data/token/communication key are transient and absent from logs/exports. Shared pairing keys remain ordinary NVS secrets, not physical-access protection. A pending candidate never authorizes events on boot. Interrupted physical key writes may require authorized association recovery; the UI does not equate GATT delivery with device acceptance. Manufacturer CTR is confined to provisioning; runtime never falls back from GCM. Diagnostic short-prefix events cannot enter the current strong-assurance relay planner; no physical action is wired. A recognized incoming event is recorded once independently of notification-delivery success.


Guided setup now retains only the manufacturer token/region in ESP RAM for at most ten idle minutes (timer expiry or explicit logout/cancel/finish). Password is cleared after the login attempt and is not re-entered for device selection. Pairing requires a currently account-matched nearby device. Friendly device labels and MAC are UI metadata, escaped as text; account token/key/frames are never returned. A 32 KiB device-list response/32-device buffer bounds setup memory; failures are explicit. Neither this cloud token nor the wizard is a custom local ownership/bootstrap system.

Multi-keypad V1 isolation: keys/nonces/session cache and pairing generation belong to a single registered device. MAC is a routing identifier, not cryptographic authenticity. Same numeric credential references on different keypads remain distinct; Lock rules explicitly name device/generation. Re-pairing invalidates only that device's local mappings. The private NVS registry includes keys and must never be exposed as an ordinary export; its CRC is not authentication or encryption. Shared GPIO execution remains single-owner and is not yet integrated in the diagnostic firmware.
