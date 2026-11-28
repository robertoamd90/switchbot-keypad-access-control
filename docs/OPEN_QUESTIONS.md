# Current V1 open points

ADR-019 supersedes earlier prerequisite/gate wording. The complete previous register is retained in history/PRE_V1_OPEN_QUESTIONS.md as historical evidence; it does not impose current V1 requirements. Continue independent work when a scoped item is blocked. No repeated protocol-security research without new evidence.

| ID | Item / next action | Scope/status |
| --- | --- | --- |
| V1-1 | Confirm authoritative maintainer GCM branch among the three already compared; identify any authorized redacted captures | Needed to finalize protocol reference; existing research supports planning/independent facts work, not a blanket development stop |
| V1-2 | Authorized C3 SuperMini identified/flashed: rev v0.4, XMC 4 MB; ESP32 hardware and Touch model/firmware/association state remain unknown | C3 AP/DHCP/server and native BLE/GCM/active-scan tests observed under explicit authorization; real STA and Touch/relay proof still pending, not all software work |
| V1-3 | No detected license on bridge/fork reference implementations | Blocks copying affected code/tests/assets. Independent implementation from facts continues; maintainer-owned separable reuse needs actual rights evidence |
| V1-4 | Small AP/admin adaptation decision: AP credentials, optional authentication/confirmation UX and recovery without silent reset | The initial forced-auth increment was rejected by the maintainer. Corrected: BBB optional/default-off auth and confirmation/show controls implemented; real SuperMini HTTP/login/two-reboot checks and isolated browser UX checks pass. No further advanced auth work needed for V1. Shared lab factory AP default retained/documented; AP editing/control and network scan/select are now exposed under ADR-023; actual provisioning/recovery and request-rate behavior remain to validate; no certificate/USB framework required |
| V1-5 | Available native verification/event semantics and credential ID lifecycle after re-enroll/reset | Observe during Touch prototype. Implement supported checks; diagnostic display first. Explicit assurance adapter needed because current planner rejects LIMITED_NATIVE; do not silently relabel it |
| V1-6 | Remove BBB AP→BLE stop/start coupling and compile-time board references in reused paths | Dependencies/calls removed in V1-A source. Physical BLE coexistence/outage proof still pending |
| V1-7 | Remaining BBB file/asset/transitive notices at pinned commit | Scoped audit when importing each component; console audit already complete, no Phase 0 repeat |
| V1-8 | Runtime module declarations, relay electrical bias/polarity and safe boot/reset; optional templates | Keep existing validator; actual hardware measurements required before physical safety/support claims |
| V1-9 | Bind persisted hardware/credential/rule changes coherently and handle credential-slot reuse | Integrate existing config/store/planner/executor, no new general-purpose configuration framework |
| V1-10 | Current 4m-dev-v2 layout vs simplified runtime; no v1→v2 OTA migration exists | Preserve layout until a concrete footprint/compatibility reason changes it. Encrypted owner-store provisioning is not a V1 requirement |
| V1-11 | MQTT nonblocking behavior; console/history redaction, retention/time/loss; OTA/browser packaging by SoC/layout | Later V1-D work in that order; retain existing tests/tooling |
| V1-12 | Production residual risk, named hardware/outage/power/OTA results, notices and private vulnerability channel | Before production/public distribution; distinct from isolated interoperability development |
| V1-13 | PR #10 advanced worker relevance | Verified open/unmerged during recovery. Defer/exclude from V1 default startup; no merge just because tests pass. Preserve branch/history; assess independently of useful crypto/hardware code |
| V1-14 | Permissions/usage and hardware availability | No approval bypasses. If unavailable, retain local reviewable work and report exact blocked operation; continue independent tasks where feasible |

HTTPS, certificate installation, custom USB ownership, mandatory encrypted NVS/eFuses, advanced session/worker/entropy frameworks are removed from the mandatory V1 register. Their previous research remains deferred evidence. Naming, acknowledgement, GPL policy and initial SoCs are settled.

| V1-15 | Live browser/STA/reboot tests | C3 clean serial boot passes; no Mac Wi-Fi/VPN changes authorized. Use a separate client/phone for live HTTP setup, then record Wi-Fi persistence/recovery. No private home-network credentials are requested or read by tooling. |

| V1-16 | Actual account/provisioning interoperability | Independent source/negative tests/builds ready. Needs local account entry and named authorized Touch; no credentials in chat. MFA/API changes, GATT/application ACK semantics, key-write interruptions and reconnect require physical evidence. A successful GATT write is not pairing proof. Candidate records stay inactive on reboot; retry/recovery required after uncertain interruption. |

| V1-17 | BBB UX baseline and guided named-account setup | Implemented navigation/status/cards/theme, real Wi-Fi scan/select/AP settings/captive redirect; wizard account → named nearby device with visible MAC → progress → credential test. Native Wi-Fi scan sees 10 networks (no names logged); browser/host fixtures pass. Actual account payload size/MFA, friendly-name persistence and physical wizard success still need the authorized Touch/account. No accepted V1 feature is descoped. |

| V1-18 | Account profile error reported live | Reproduced/fixed a cached-small-body HTTP bug; three new failures-before/passes-after cases, 14 cloud tests and both builds pass. No region default changed. Confirm with real user retry; further profile/region errors need precise nonsecret diagnostics, never raw account bodies/tokens. Updates now must preserve Wi-Fi by app-only flashing in the verified active layout, without NVS backup/erase. |

| V1-19 | Live device-list failure after profile fix | Removed verified peak-memory inefficiencies and installed precise nonsecret HTTP/API/byte diagnostics. 18 cloud cases and both builds pass; actual root response/status and real list success await retry. Do not guess a region or expose server/account bodies. No Wi-Fi/NVS erasure for updates. |
