# Implementation status and evidence

## Keypad removal and text hardware templates — current follow-through

Added controller-local Remove keypad on its dedicated page, scoped credential/Lock/name/history cleanup, BLE session disconnection/key clearing, preserved unrelated devices/shared actions/output definitions/Wi-Fi, and an authoritative empty association table when the last keypad is removed. Access revocation persists first; failed key-store cleanup leaves a visible retry with mappings possibly already revoked. No physical keypad credentials/account data are deleted. Pairing-generation high-water is retained across removal and reserved before physical association writes. Pre-edit queued events are discarded before binding. Device-table compaction remaps retained Lock rule IDs without losing the other keypad's assignments.

Replaced file-only hardware template import/export with an editable multiline SKAC JSON field: load current, paste/edit, copy and Apply. Schema/chip/GPIO validation and original-revision conflict handling preserve invalid/unsaved drafts. The local private installer is served from `build/installer` at http://localhost:8080 while its local server is running; no public hosting or USB flash was performed.

Validation: full sanitizer suite 35/35 passed (56.88 s); after final additions, focused touch_store/local_http/access_settings tests pass 3/3 (0.32 s), including preservation of the remaining keypad's Lock assignment, removed-source export rejection, empty table decoding, and malformed/origin/auth/failure request paths. Synthetic browser checks pass for template parse/chip/revision errors, retained drafts, source-specific removal confirmation/cancel and mobile widths 320/390/1280. Intentional removal of the maintainer's real Touch was not performed. Full interrupted multi-store removal and real remove/reassociate remain pending. Final ESP32/C3 builds pass without compiler warnings. Final images: esp32: 1317984 bytes, SHA256 `f9f035115e0c1ac12d842698faf37d99d92bb6b23997f7b4267e9614956f0015`; esp32c3: 1404048 bytes, SHA256 `69f6d84a266d0db0b6f751bd71182b1f9781e52630ddd632cd6ffa8dd4a9f630`. The installer bundle has been regenerated with these images. On the actual C3, supported OTA reaches VALID and serves the new template/removal UI; malformed/unknown removals and wrong-target templates return 400 without changing configuration or association. A repeated complete postboot configuration/Wi-Fi/association comparison passes. The first pre-update in-memory snapshot comparison failed without identifying which field differed; no snapshot was retained as a board backup. This initial discrepancy is tracked as V1-27, not claimed resolved by later passes.

## Integrated V1 access prototype — current increment

Implemented and installed: BBB-based Wi-Fi/AP/optional auth and guided association; dedicated keypad cards/pages; observed credential names, enable state and up to four shared actions; existing local registry/planner/executor wired to native GPIO pulse/on/off and separate bounded MQTT publishing; target-bound runtime relay templates; per-keypad 24-decision RAM history; fixed redacted 48-record SSE diagnostics; access-only configuration export/restore/reset; project/chip/layout-checked manual OTA; private chip-based browser installer for ESP32/C3. The enhanced fingerprint warning is at fingerprint/action assignment, not hardware association/Activity. Account login has explicit busy feedback. Background refresh preserves draft inputs and original edit revisions.

Local events enter a fixed 32-item queue only after supported transport verification. The internal native path retains LIMITED_NATIVE; strict public evaluation still rejects it. Unknown/disabled/stale/unconfigured/invalid inputs do not authorize actions. GPIO runs before MQTT enqueue; broker work is separate. Configuration revision is stamped at ingress so a pre-edit queued event cannot act under a newer policy. Hardware changes stop outputs and disable affected assignments for review. Flash persistence and JSON serialization are outside the local mutex. Observations/history do not write flash per access. Ordinary profile NVS is versioned/target-bound and separate from Wi-Fi/admin/broker/pairing secrets.

Validation obtained:

- Host sanitizer suite **35/35**, 54.72 s; focused additions include JSON roundtrip/reset/restore, target/device-generation rejection, UTF-8 labels, all export allocation-failure points, local native admission/default denial, scoped Lock/credential policy, duplicate/conflicting actions, and pulse completion despite MQTT failure. Existing actual library GCM KAT/tag-rejection and cloud/HTTP/auth cases remain passing.
- ESP32 and ESP32-C3 builds pass without compiler warnings using the pinned SDK and exact cJSON/MQTT locks. Both lab-test build options are OFF. No broad dependency/SDK upgrade.
- Isolated exact-HTML browser checks pass per-device status/rows, identical-ID source isolation, unsaved-value preservation, multiple-action save requests, action creation, separate association/busy login, enhanced warning placement and mobile widths 320/390/1280. A real eight-second wait verifies highlight expiry without polling extension. Additional concurrent-edit tests confirm original credential/action/output revisions and draft preservation on conflict.
- Native C3 HTTP checks pass temporary unassigned action save/delete, nonempty action persistence across app-only update/reboot, reserved USB GPIO rejection without an output being configured, access-only export/restore roundtrip, wrong-chip restore rejection, and redacted GET responses across nine service endpoints. The temporary public-fixture action was removed. Existing Wi-Fi/Touch address/generation are retained. Fresh advertised battery became available. No actual PIN, biometric, key, confidential frame or identifiable access record was committed as a fixture.
- Actual redacted async SSE responds with boot/log events. Actual OTA rejects wrong layout and truncated image, retains the running slot and resumes the service. The first repeated-update test exposed missing confirmation for the already-enabled rollback bootloader; fixed with a short local-health confirmation task (auth/access/BLE readiness, no Wi-Fi/broker/internet gate). A standard reset demonstrated fallback from the unconfirmed image to working ota_0 with data retained. Two subsequent OTA updates **0→1→0** both reach `ESP_OTA_IMG_VALID`, preserve settings/Wi-Fi/pairing and permit the next update. Anti-rollback is disabled and firmware secure_version is 0; no eFuse provisioning, board backup, NVS erase, partition/bootloader rewrite or Mac network change was performed. Power-cut/migration/long-duration rollback coverage remains open.
- Private installer bundle generated in ignored `build/installer`: both chip manifests, all four parts per chip, SHA256 and exact DIO/4MB/frequency boot headers check. ESP Web Tools 10.5.2 loads in isolated Chrome, Web Serial is available on localhost, all firmware links return 200, no board selector exists and mobile layout passes. USB browser flashing was deliberately not attempted on the configured controller; no public site/release/Pages deployment occurred.

Final images: ESP32 **1,312,544 bytes**, SHA256 `4e32940e4ec8e60cbe064ea924d3fab9464fdde1e3b029697aa499afbde1610e`; ESP32-C3 **1,398,592 bytes**, SHA256 `f985f70486e0c1bfbe1b9bb4eb5c8c8f285b5c994db71d29065b65c1b923e916`. Version `0.1.0+4m-dev-v2`. The connected authorized C3 ends this test in **ota_0 (0x40000), VALID** after exercising both slots; always read `/api/system.running_offset` rather than assuming that address for future maintenance. Earlier sampled API heap was 58,968 bytes / largest block 49,152; this is an initial-load sample, not a maximum populated configuration or setup-concurrency guarantee.

Remaining acceptance: fresh post-update finger/PIN/NFC/Lock → saved mapping → isolated physical relay/MQTT outcomes, actual relay wiring/polarity/boot behavior, router/broker/AP outages with physical events, second Touch concurrency, spare-device browser flash, realistic full configuration/JSON peak RAM, power interruption and stability. Current configured output count is zero; no actual relay or arbitrary test GPIO was activated. Device-side credential creation/removal and optional HA remain follow-up roadmap work. This is a usable development prototype, not a production or universal-hardware certification.

## Early multi-keypad foundation / enhanced warning

Implemented four association records/three NimBLE links with independent peer key/session/nonces, source-labelled twelve-event history, and a private versioned codec with single-pair legacy loading. Re-pairing replaces only the selected association. The shared local planner now binds up to four device/generations, scopes Lock rules and selectively invalidates re-paired credentials/rules. No relay/MQTT integration is claimed. Enhanced IDs remain separate and may manually share actions; Activity explains this. Keypad cards show name/model/MAC, battery or unknown state and reading age, with bounded idle scan refresh.

Validation: full sanitizer host suite 34/34 passed (55.58 s); after adding interleaved peer crypto and multi-device/shared-action/Lock/re-pair tests, focused touch/store/access/executor checks 4/4 passed. One new test fixture initially allocated an undersized cipher buffer; sanitizer caught it, fixture corrected to the API's 16-byte requirement, rerun passed. Native ESP32/C3 final builds passed without compiler warnings, same pinned SDK/layout; three connection configuration verified in generated settings. Existing BBB UI regression passed, plus synthetic multi-card/history/battery/XSS/warning/mobile 320/390/1280px checks and visual inspection. Host access core is 13,608 bytes (one shared policy), maximum plan 2,096 bytes; private wire table max 380 bytes, diagnostic history fixed twelve records. Additional controller-memory/coexistence effects need measurements.

Final images: ESP32-C3 1,297,216 bytes, SHA256 `7baf38c6b52388ab53cb9b4fdda79f6ddeae8d81545a84a6b908fd1792e428b0`; ESP32 1,218,048 bytes, SHA256 `e33a484c42a740b9deef1626e23fdd02e26426cd7fa3396768514c2dde01518a`. C3 application-only installed at verified ota_0 0x40000; no backup/NVS/partition/bootloader write or Mac network change. Read-only postboot HTTP confirms saved Wi-Fi reconnect, existing device address/generation retained, storage healthy, BLE ready and updated UI served. One association loaded; no fresh battery advertisement had been obtained at this check, displayed as unknown. No two-device physical test, fresh post-update credential test or relay test is claimed. Second Touch is required for multi-device physical acceptance; local learning/GPIO/MQTT integration remains next independent work.

## First real Touch events / enhanced-fingerprint clarification

The controller's HTTP normalized history is now reachable from the existing Mac network using a direct per-request connection (no proxy/network setting change). Read-only status confirmed pairing active, no setup worker running and recognized fingerprint events. Five live diagnostic records contained three distinct native references for two physical fingers; user confirmed enhanced enrollment. The bridge reference reads the same byte, with a display-only offset. No raw data, identifiers or secret were committed as fixtures. The known enhanced-slot behavior explains multiple sensor references and allows separate references to be manually mapped to the same action; logical grouping is optional and the decoder never merges slots. Activity now calls these fingerprint values sensor slots rather than presenting them as logical credentials. Additional cloud credential/group imports are excluded by maintainer instruction.


## Account-only selection UX amendment

The maintainer removed the redundant ownership/model-confirmation checkbox. Normal setup lists only account-matched nearby keypad candidates with name/model-family/MAC, then enables association on selection. Pair API now accepts only the selected device ID; native account/session/nearby eligibility remains mandatory. Source/tests are prepared with 19 focused cloud/HTTP cases passing; device installation must not interrupt an in-progress physical association. No broader scope or cryptographic check is changed.


## Device-list failure follow-up (2026-11-28)

Live retry advanced beyond profile resolution but reported device-list failure. Exact server/root failure remains unconfirmed; no account response was captured. Inspection found avoidable peak memory: a full 32-KiB buffer was allocated before TLS, JSON was parsed while TLS allocations remained, and the complete body was duplicated. The client now grows the response only as needed, releases TLS before JSON parsing and detaches the body instead of duplicating its tree. Existing response/verification bounds and selected account region are unchanged.

Failures now identify the operation and safe reason plus numeric HTTP/API status and consumed/announced byte counts, without raw server messages/bodies, account identifiers, token or key. Invalid/missing Items has an explicit schema error. All 18 focused cloud cases pass with sanitizers, including a synthetic TLS-live JSON-allocation constraint, fragmented growing device response, HTTP/API error redaction, oversized announced length and truncated response. Both native builds pass without warnings/errors. This improves a verified client inefficiency and exposes the actual next failure; it does not claim the live device list is proven working before user retry.

Normal application-only C3 update retains Wi-Fi/NVS and lab flags OFF. C3 image 1292624 bytes, SHA256 da0130c882788e2cee986066fbacd5ce224c9bb730ee64613f00b04af4093dd6; ESP32 1213520 bytes, SHA256 c54433bea86d4965596c18b51b068f3abbe3fa56d377afbcc362464b48ce72fe. No board backup or Mac network changes.


## Account profile cached-body fix and product copy (2026-11-28)

The maintainer reported `SwitchBot account region unavailable; retry later`. A concrete SKAC HTTP defect was reproduced: IDF `fetch_headers()` can fully receive a small response into its unread body cache, while `is_complete_data_received()` already returns true. The previous precondition skipped reading that cached profile. Pinned SDK source confirms distinct parser-completion/cache-consumption behavior; this can produce the reported error without choosing a regional endpoint. Actual account confirmation remains pending a retry, so this is a reproduced defect/fix, not proof that every possible account-region failure is resolved.

The client now drains `esp_http_client_read()` regardless of initial completion, then checks completeness/announced length and enforces the existing size bound with one extra byte for overflow detection. Three new cached-profile/all-cached/chunked-cached cases fail before the fix and pass afterward. All 14 cloud cases pass with sanitizers; both SoC builds pass without warnings/errors. Routing remains global account login/userinfo followed by returned region; no forced US/default-region change was added. Error text distinguishes failed profile retrieval from a missing usable region.

Visible header/title now use the full SwitchBot Keypad Access Control name; internal BBB comparisons are removed from product copy while license/source/project attribution remains. Exact-HTML browser checks pass the existing workflow plus full header/title, clean visible copy and no overflow at 320/390/1280 px. The normal C3 image was updated **application only at 0x40000** in the known unchanged active layout; no NVS/bootloader/table/OTA-metadata writes, erase-flash, backups or Mac network changes. Filtered normal boot confirms BLE/web ready and **saved Wi-Fi reconnection PASS**, without recording SSID/password/IP. Both lab options OFF. C3 binary 1291584 bytes, SHA256 2d2f8e829f8405d19a79b5f454de1c322ef485f513a149b126a097dd980d4677; ESP32 1212448 bytes, SHA256 38139ffe2a9949def9b7c8df77fe007ec5b4feb8dac0ca0ae2ba976ced19e7c5.


## Current BBB interface and guided-device correction (2026-11-28)

The maintainer rejected the flat form page and missing network discovery as an unauthorized reduction of the BBB baseline. ADR-023 restores actual BBB navigation/status/cards/theme, automatic Wi-Fi scan/select/rescan, AP settings/control, saved-network clearing and captive-portal redirect. Local authentication remains optional/default off under System, with confirmation/reveal preserved. Touch setup is now account → named nearby account device (model/family and MAC visible) → actual progress/error → live credential test; no manual MAC entry or combined address/account form. No accepted V1 feature is removed.

Verified: all 26 host cases PASS (56.52 s, ASan/UBSan); new device-list cases cover named records, address parsing, malformed/empty/over-limit responses. HTTP cases cover scan success/empty/busy/error/configured-auth denial, AP redaction/confirmation and captive redirect. Exact-HTML isolated Chrome checks PASS BBB navigation/hidden unrelated tabs, auto scan/sort/dedup/selection, empty/busy recovery, safe SSID text, theme, optional-auth confirmation, account-password clearing, name + secondary MAC, explicit model confirmation, actual-status progress/test-before-finish, logout, all four tabs at mobile width and no uncaught JS error. Browser account/cloud/BLE responses are synthetic, not physical association proof.

Authorized C3 native lab PASS: BLE/web boot, real GCM roundtrip/bad-tag rejection, BLE scan start/completion and **Wi-Fi scan with 10 networks**. No SSIDs logged or backed up; no account request, pairing or GPIO call performed by that test. Both normal ESP32/C3 builds pass without warnings/errors and disable both lab options. The final normal C3 was flashed without settings erasure/backups; filtered serial boot confirms BLE/web ready with no lab execution or observed boot error. The Mac Wi-Fi/VPN was not changed. Current normal binaries: C3 1291376 bytes, SHA256 d242c9987898f2eb61be2ce10a43bdfff45a46cd1e847fec6ea5a7c81e676830; ESP32 1212256 bytes, SHA256 c1d1687fad24d7c92b1a6ca7bca9202eafad4d5a102f0973c02bf5094f76c033.

Still pending: real SwitchBot account/MFA/device payload, named Touch physical association/credential/reconnect, live STA handoff/recovery and subsequent local rule/relay integration. All earlier image hashes/status sections below are historical evidence, not current installation identifiers.


## Current Touch diagnostic increment (2026-11-28)

Independent `skac_touch` now implements bounded Touch runtime framing, actual library GCM prefix verification, supported method/raw-reference decoding, immediate diagnostic events and exact retry dedup. `touch_manager` adds native NimBLE discovery/GATT, a transient account/provisioning worker and versioned ordinary-NVS pairing records/generation. The local UI selects a discovered candidate, requires physical Touch/ownership confirmation and reports configuration sent pending real credential verification. Account data/keys/frames are not returned/logged. Local events do not depend on cloud/network calls; no GPIO provider is connected.

Actual evidence: both ESP32 and ESP32-C3 normal builds pass. All 22 host cases pass with ASan/UBSan; new cases use the real pinned external GCM known-answer self-tests and independently authored synthetic protocol/HTTP/cloud fixtures. Cloud transport is mocked, not real TLS/account evidence. On authorized C3 SuperMini: native BLE + web boot, real native GCM roundtrip and bad-tag cleanup, active scan start and completion all PASS. The opt-in lab BLE image makes no pairing/account/relay calls; normal image disables both lab options. Isolated Chrome tests of the exact embedded HTML pass optional-auth/confirmation/show controls, no horizontal mobile overflow, required Touch confirmation, clearing the transient password, preserving selection, saved Wi-Fi-password omission and BBB IP handoff. The fixture server is mocked, not radio/hardware UI proof.

Still unverified: real SwitchBot account endpoint compatibility/MFA, manufacturer provisioning acknowledgements, an identified authorized Touch's association/credential events/reconnect, real STA provisioning/recovery, offline local-access/relay behavior and ESP32 physical hardware. Do not call V1-B accepted until a real supported credential is repeatedly displayed. PR #10 remains deferred; PR #11's BBB AP/web CI passed and was merged preserving history. No public release/distribution or production deployment.

The following earlier records preserve chronology and scoped evidence; current implementation above and ADR-021/022 govern.


## Current correction — optional authentication (2026-11-28)

The first V1-A upload incorrectly required account creation and lacked confirmation/reveal controls. The maintainer rejected that unrequested deviation from BBB and reported inability to log in. ADR-021 supersedes all mandatory-auth/first-use STA gating in the initial record below. This was not an accepted product requirement.

Current source/normal image: optional HTTP authentication off by default, Wi-Fi usable without an account, GET/POST /api/auth/config settings, password+confirmation and show/hide controls. Mismatches reject before saving on both frontend and firmware. Disabled hidden auth fields cannot block saving after a mismatch; enable/login/disable works without factory reset. The Basic challenge declares UTF-8. No advanced owner/session/worker/TLS requirement is added.

Actual evidence: 14/14 host cases passed after the optional-auth change; four changed HTTP/BBB-auth cases passed again after final request-validation edits. A real isolated Chrome UI test checked default-off state, visible Wi-Fi, matching-field requirement, mismatch causing zero requests, show/hide for both fields, disable-after-mismatch and a 390px layout with no horizontal overflow. Its backend is explicitly synthetic; these are frontend tests, not radio provisioning proof. The integrated automation runtime was unavailable; a separate temporary headless profile was used and closed without touching the maintainer's browser/network.

An isolated developer image tested actual HTTP over loopback, real native Basic decoding/SHA256/NVS and two software reboots on the SuperMini. All functional checks passed: anonymous access with auth off, mismatched confirmation rejected without enabling auth, explicit enable, anonymous denial while enabled, correct UTF-8 login, enabled state/login after reboot, explicit disable, anonymous access restored, disabled state/access after reboot. The public synthetic test account was then removed. An earlier run was disrupted by opening a serial monitor/reset during the test; its state-marker failure was not valid product-persistence evidence. The controlled run flashed without auto-start, used one reset and kept serial open; both intentional reboot stages reported software reset and passed.

Normal firmware excludes main/lab_http_test.c (SKAC_DEVICE_HTTP_TEST=OFF) and was installed after regression, with no test account. The lab image uses a separate SKAC_BUILD_ROOT and is never a distribution artifact. Source/build identity and final sizes are recorded in the follow-up validation record; no board backups, eFuse or Mac Wi-Fi/VPN changes. Ordinary HTTP trust limitations remain explicit. Touch integration is the next product priority, not more auth infrastructure.

## Current V1 status — BBB AP/web increment

ADR-019 and V1_RECOVERY_PLAN.md govern current work. Previous M0–M9 ordering/security prerequisites are historical; later sections retain earlier actual test evidence only. The maintainer authorized the connected USB SuperMini for isolated installation/testing and explicitly requested no backups. No production deployment or public distribution is authorized.

| Revised milestone | Actual state |
| --- | --- |
| V1-A | Wi-Fi/AP and local HTTP code implemented by BBB adaptation; builds/host tests pass; C3 lab boot/AP/DHCP/server startup observed. Live browser/setup/STA/reboot/recovery tests pending |
| V1-B | No Touch association/protocol/event implementation yet; Touch hardware/firmware and authoritative GCM branch still need clarification |
| V1-C | Existing hardware validator, credential registry/planner/executor retained; not wired to actual credentials or outputs |
| V1-D | MQTT/history/OTA/installer integration not implemented; audited console ring retained |

### Implemented and reused

Pinned BBB wifi_manager/auth_manager source and headers, selected web_manager helpers/route structure and index CSS were reused with GPL notices (P-019). Removed AP→BLE scanning and board/button dependencies. The initial prototype forced SoftAP-only admin setup before STA; this was rejected and replaced by optional/default-off BBB authentication in ADR-021. When enabled, administration uses HTTP Basic, with JSON/origin/body checks; no TLS/certificates/USB ownership/secure-store gate. Bad/partial existing auth records stay closed; no auto erase. The Wi-Fi worker starts recovery AP on reconnect attempts, independently of BLE. Settings persist in ordinary NVS; stored passwords/verifiers are removed from export paths. Main leaves all configured GPIO outputs unused and no longer initializes advanced owner/worker services.

Initial routes included forced /api/auth/setup; current six routes are GET /, /api/status, /api/wifi/config, /api/auth/config and POST /api/auth/config, /api/wifi/connect. Static embedded page covers administrator and Wi-Fi setup; further dashboard/keypad/rule/AP-settings UI remains future work. Shared factory AP password is the BBB lab default, documented in README; AP password editing is not yet exposed.

### Actual automated validation

- 14/14 host CTest cases pass with ASan/UBSan, including real adapted BBB auth with actual SHA256/cJSON, mocked NVS/semaphore tests for first setup, correct/wrong password, disabled-auth rejection, partial-record closure, write failure and verifier-export redaction. HTTP handler tests run the real route source/cJSON with SDK/network/auth doubles and check setup/AP gating, configured auth, JSON/origin/body rejection and no secret response. Mocked Basic decoding is not a wire/SDK base64 test.
- Pinned ESP-IDF v6.0.3 builds pass: ESP32 app 774608 bytes (0xbd1d0), ESP32-C3 810608 bytes (0xc5e70), each within the 0x1d0000 slot. Same source/config snapshot was verified before installation. CJSON is pinned to espressif/cjson 1.7.19~2 with target locks; host files are checked against the exact registry archive, not a nominal upstream tag.
- Embedded JavaScript passes node --check. Existing acknowledgement remains verbatim. Initial duplicate CJSON_NESTING_LIMIT macro failure was corrected using the managed component's Kconfig; no warning policy was weakened. Upstream cJSON emits macOS sprintf deprecation warnings; its source is unchanged and sanitizer tests pass.

### Actual lab installation and boot

Maintainer-identified USB SuperMini, ROM detected ESP32-C3 QFN32 rev v0.4, embedded XMC 4 MB, 40 MHz crystal, USB Serial/JTAG, /dev/cu.usbmodem3101. Secure Boot/flash encryption were read as disabled; no eFuse modified. Application SHA256: 21d8eed79bbd126d459d0babe0165dad9e9587f46e7aaea2d08eff6c153fe951.

A first standard flash preserved stale BBB settings and the auth loader correctly rejected the incompatible record. Full erase was initially rejected by automatic approval; after citing the maintainer's explicit wipe instruction and observed stale-state error, it was approved and executed. Clean reinstallation hashes were verified by esptool. No flash backup remains; an earlier task-created backup was canceled/deleted on instruction, and no further backup was made.

Clean serial boot observed SoftAP mode, DHCP 192.168.4.1, AP SKAC-C1E085 and successful local HTTP server start with no auth-load error. This proves boot/startup only, not browser reachability or a provisioning roundtrip. No relay pin was assigned/activated by application code. The Mac Wi-Fi/VPN was not changed, per maintainer instruction; direct HTTP/browser tests require a separate client. No actual keypad event, BLE coexistence, standalone relay outage, electrical safety, power-cut, OTA or soak result is claimed.

## Historical foundation evidence (pre-recovery)

The following records describe their original increments/branches. Their old next-step/gate statements are superseded by ADR-019 and the current status above. PR #10 remains deferred/unmerged; its branch/code are preserved, not included in this main-based V1 branch.

## First foundation increment

Objective: reproducible development SDK/SoC builds and safe nonsecret persistence with no actuation. New code is independent GPL-3.0-only material, documented in PROVENANCE.md. ADR-009/010 describe scope/baseline and persistence semantics.

Actual validation on macOS arm64:

- `scripts/test-host.sh`: PASS, 2/2 CTest suites using AppleClang 21, strict warning-as-error checks, AddressSanitizer and UndefinedBehaviorSanitizer. Includes all truncated input lengths for the sample, one-byte corruption at each position, version/target mismatch, canonical fields and bounds, pin/name conflicts, both staged write failure boundaries, post-commit error, readback corruption, stale generation and refusal to revive damaged committed data.
- `. /private/tmp/skac-idf-v6.0.3/export.sh` then `scripts/build.sh esp32`: PASS, minimal dependency build, app image `0x1fd60` bytes (130400), development app slot `0x1e0000` bytes.
- Same SDK, `scripts/build.sh esp32c3`: PASS, app image `0x1fdb0` bytes (130480), same development app slot.
- SDK checkout verified at `76f5dedd9950a3012fee8fb7d5586df21fc67802`; compiler family esp-15.2.0_20251204. Missing official OpenOCD/ROM tool versions were installed without removing existing tools. The build configurator required sandbox escalation for a process-table read; no source workaround weakened checks.

The final minimal builds were rerun after enabling ESP-IDF MINIMAL_BUILD; image sizes above refer to that final configuration. No unrelated reruns were used to imply broader coverage. Hosted private CI run [46045105484](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46045105484) passed all three jobs: host sanitizer tests and ESP32/C3 builds for commit `369d20660947c029881f6f16e150b440b5075787`.

## Limits

No network listener, BLE stack, ownership provisioning or GPIO activation exists yet. An initial protected owner-store adapter now exists; generic unprotected devices cannot use it. The local policy planner is implemented separately and is not connected to runtime events or outputs. Startup reads nonsecret config, validates hardware, runs fixed diagnostics/primitive self-checks and creates an empty blocked auth worker, leaving all outputs disabled; missing state uses an unassigned in-memory default, corrupt state refuses recovery-by-erase. Structural config validity is not electrical pin safety. Physical power-cut behavior, hardware support, timing/heap margins, radio compatibility and OTA recovery: NOT RUN. A serial device was observed but not identified, opened or flashed.

## Hardware validation increment

Objective: reject unsafe assignments before any GPIO writer exists. Added skac_hardware with mandatory conservative target reservations, input/output capability checks, optional LED/button handling, module-confirmation gate and extra peripheral reservations. Native masks come from the selected IDF SoC; no board firmware profiles or arbitrary first-boot assignments. Startup refuses assigned hardware until a module declaration is available; a generic unassigned config remains valid.

Host sanitizer validation now passes 3/3 suites (config/store/hardware), including module uncertainty, memory/strap/debug/USB/console conflicts, input-only output rejection, target mismatch and invalid policy. Final native builds passed after the include correction: ESP32 app `0x1ffc0` bytes (131008), ESP32-C3 app `0x20020` bytes (131104). Physical measurements remain NOT RUN. An initial ESP32 compilation exposed a missing esp_bit_defs.h dependency of SDK capability macros; the explicit include was corrected, with no hard-coded replacement capability mask.

## Local credential/rule core increment

Objective: independent default-deny policy planning against synthetic internal verification envelopes, not a protocol or physical-access implementation. See ACCESS_CORE.md and ADR-011 for the model and boundaries.

`skac_access` now scopes references by keypad/pairing generation/method, validates/copies bounded RAM policies with expected revisions, resets mappings on re-pairing and produces ordered version-bound action plans. Unknown/disabled/unverified/stale events deny with no retained actions. Internally verified denied events are consumed, so later configuration cannot replay them. Matching rules cannot issue multiple commands to one output. No GPIO/MQTT/storage or network calls exist in this component.

Actual host result: 4/4 CTest suites pass under ASan/UBSan and strict warnings; policy tests include negative evidence/freshness/reset/conflict cases, explicit Lock and maximum 128-action ordering. On host, core state is 12896 bytes and maximum plan is 2096 bytes; this is not an embedded runtime budget measurement. Final ESP32 and ESP32-C3 compilations pass with the skac_access component built. App images remain 131008/131104 bytes because no production event source invokes the planner yet; linker removal of unused code is not runtime integration evidence. No production protocol adapter can currently mint accepted verification envelopes. Policy persistence, learning, dispatcher, physical execution and authenticated UI remain unimplemented.

Hosted CI for GPIO increment [46045773750](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46045773750) passed host and both targets; PR #2 was integrated after those checks.

## Generic action executor increment

Objective: bounded GPIO-first execution semantics and independent MQTT enqueue through injected internal providers, with no native hardware/network adapter or runtime activation. See ACTION_EXECUTION.md and ADR-012.

Added complete plan prevalidation, consumed-plan sequence tracking, policy/hardware generation checks, explicit arm/disarm, inactive initialization, non-extending pulses and periodic expiry. Ambiguous driver errors latch a fault, stop subsequent GPIO and attempt safe shutdown; later recovery does not re-arm automatically. Reconfiguration rejects stale policy revisions, decreasing hardware generations and changed hardware hidden under an unchanged generation. MQTT drops do not fault local execution.

Actual host result: 5/5 CTest suites pass with ASan/UBSan/strict warnings. New fake-clock/provider cases cover offline ordering, no partial admission, deadlines/retrigger, stale/duplicate input, overflow, driver failures and recovery. Host linkage now links each test only to its own component to remove duplicate-library warnings. Final ESP32/C3 compilations pass with the executor component built; app images remain 131008/131104 bytes because no runtime owner invokes it yet. This is compile coverage, not physical/output integration. Physical GPIO/pulses/broker/outage and watchdog behavior remain NOT RUN. No executor is instantiated at boot.

Hosted CI for the policy increment [46046871064](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46046871064) passed host and both targets; PR #3 was integrated after those checks.

## Audited BBB diagnostic ring adaptation

Objective: reuse the licensed bounded console ring while removing an unsafe broad log-capture boundary. Source/header audit and notices are in THIRD_PARTY_NOTICES.md and P-012. Fixed-code messages with monotonic metadata cannot accept arbitrary secrets or raw protocol text; no global SDK vprintf hook is installed. Boot status now records reviewed diagnostic codes. RAM retention is 48 lines of 160 bytes; reads are capped at eight records per critical section, with uint64 sequence/gap handling. Access history and HTTP/SSE remain separate/unimplemented.

Actual host result: 6/6 CTest suites pass with ASan/UBSan and strict warnings, including eviction/cursor and four-producer console tests. Final native builds pass: ESP32 app 0x202a0 bytes (131744), ESP32-C3 app 0x20180 bytes (131456). The diagnostic component is actually called for fixed boot status, unlike the still-uninvoked policy/executor components. Concurrent host execution is not a native timing/interrupt or complete race/privacy assessment. No hardware/SSE or network service was activated.

Hosted CI for the executor increment [46047817073](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46047817073) passed host and both targets; PR #4 was integrated after those checks.

Hosted CI for the audited console increment [46048572338](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46048572338) passed host and both targets; PR #5 was integrated after those checks.

## Next M1 security scope

ADMIN_SECURITY_DESIGN.md records a concrete proposed ownership/HTTPS/session/entropy design grounded in pinned SDK source and current primary OWASP/Espressif documentation. It creates no endpoint or secret. Those state/crypto boundaries and initial protected owner coordination are now implemented; next work is native worker/entropy and authenticated transport integration; certificate trust UX, native timing/entropy, storage key protection and physical recovery remain final-review/validation items.

## Real pinned cryptographic primitives

Implemented skac_crypto using PSA SHA256/PBKDF2-HMAC-SHA256, library comparison/zeroization, strict input/work bounds and cleanup on errors. The external SDK submodule is pinned separately for reproducible host tests; both existing-SDK and cache-fetch paths have been exercised. Host minimal symmetric configuration is deliberate and distinct from native IDF drivers. The main startup now owns a temporary documented entropy window, initializes PSA and calls lightweight known-answer checks, always closes the window and stops on failure. It generates no account/key/token and does not claim a post-window entropy adapter.

Host tests use actual crypto, including RFC7914 vector prefixes, not crypto doubles. Final host result: 7/7 CTest suites pass with ASan/UBSan, including the selected external crypto targets, using the verified cache-fetch source. Native ESP32/C3 builds and linkage pass: app images 0x347f0 (215024) and 0x36a90 (223888) bytes respectively. No native startup check, radio entropy quality, physical random measurements or password work-factor timing was run on hardware. No account/session/secret store or web listener is implemented by this increment. Source/licenses and limits: CRYPTO_BACKEND.md, P-013 and THIRD_PARTY_NOTICES.md.

## Internal owner/password/session core

Implemented skac_auth with closed initialization, strict bounded UTF-8 password objects, sensitive versioned salted owner records, one completion-owned worker reservation, current-generation verifier comparison and bounded RAM sessions. Workers receive salt/cost only, never the expected verifier. Timeout/revocation does not free a running worker slot. Bearer hashes, session CSRF nonce, explicit read/change grants, idle/absolute expiry, rate limits, overflow/clock/RNG failure handling and destructive transient cleanup are implemented; no owner or session is initialized at firmware boot.

Actual initial host validation passes 8/8 CTest suites with ASan/UBSan and strict warnings. Auth tests include actual record creation and actual correct/wrong worker derivations at 600000 iterations; session-state fixtures reuse a known derived result explicitly and are not crypto tests. Final reload/zero/collision/worker-ACK cases pass: 8/8 host suites (auth suite about 51 seconds with instrumented real KDFs). ESP32/C3 compilations pass with skac_auth built; app images remain 215024/223888 bytes because session/worker APIs are not initialized or invoked at boot. This is compile coverage, not runtime admin integration. No HTTP/HTTPS endpoint, protected persistence, native CSPRNG adapter or worker task is implemented by this increment. Native timing/entropy/lock/physical tests remain NOT RUN. See AUTHENTICATION.md and ADR-015.

Hosted CI [46051167518](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46051167518) passed the PSA backend host/ESP32/C3 jobs; PR #6 was integrated after those checks.

Hosted CI [46053313369](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46053313369) passed all host/ESP32/C3 jobs for owner/session commit `0675307`; PR #7 was integrated after those checks.

## Protected owner persistence increment

Objective: retain a typed owner record only behind an explicit protection boundary; distinguish absent/corrupt state without reopening ownership. Added skac_owner_store canonical single-blob encoding, KDF/version checks, generation CAS, constant-time library readback comparison, failure cleanup and pre-IO protection checks. Native startup requires existing flash encryption/protected NVS keys and exclusively opens the secrets partition securely; it generates no keys, erases nothing and programs no eFuses. The boot path only loads/wipes a record and keeps administration closed. Other secrets and the authorized ownership/auth coordinator are not implemented.

Actual host result: 9/9 CTest suites pass with ASan/UBSan and strict warnings. New tests exercise every truncated length/changed byte, valid-CRC invalid canonical/KDF fields, zero sensitive fields, missing/unprotected state, stale generations, pre/post-commit faults, lost protection and readback mismatch. Protection/storage providers are fakes, not native crypto or power-cut evidence. Actual KDF/auth tests remain enabled (about 63 seconds while both cold native builds ran concurrently).

Final pinned ESP32/C3 builds pass on the new 4m-dev-v2 profile: app images 0x35410 (218128) and 0x375f0 (226800) bytes, each fitting a 0x1d0000 app slot. The native guarded probe is called and the SDK encrypted partition/key-read APIs link with the unchanged non-provisioning development security defaults. The build wrapper now isolates cached sdkconfig by profile to avoid retaining an obsolete partition path. Layout v1 cannot OTA to v2; no hardware was flashed and no existing deployment was migrated.

Native encrypted reads/writes, key loss, physical power cuts/GC/full NVS, entropy/key provisioning, session-revocation/crash coordination, hardware security profile and physical rollback threats remain NOT RUN/unresolved. See PROTECTED_STORAGE.md, ADR-016 and R14. No network/admin service or runtime access action is enabled by this increment.

## Owner/session persistence coordination

Implemented skac_owner_admin inside the existing store component: one internal auth/store owner, explicit revoke-before-reload, privately tracked durable generation, fresh CHANGE-grant revalidation before replacement, revoke-before-IO, candidate wiping and closed ambiguous failures. Success installs the checked record with all sessions revoked; an existing worker remains reserved/expired until its actual completion. Missing state never authorizes claiming. No runtime coordinator is initialized at boot.

Actual validation: 10/10 host CTest suites pass under ASan/UBSan/strict warnings (auth suite about 51 seconds); added owner_admin cases pass again after adding post-write protection/readback fault cases. Tests combine the real auth/store code with synthetic records, completion and atomic storage; they do not repeat/claim derivation, native encryption or power-cut evidence. Host coordinator state is 608 bytes. Pinned native ESP32/C3 compilations pass, app images remain 218128/226800 bytes because the coordinator is compiled but not instantiated by main. No additional runtime task/heap allocation or hardware operation is introduced.

Remaining: actual single KDF worker/queue, session-bound/expiring staged password records, trusted fresh commit request, native CSPRNG/HTTPS/ownership composition, physical crash and lock/timing tests. See ADR-017, P-016, R15. This is not an implemented end-to-end password-change interface.

Hosted CI [46054899540](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46054899540) passed host and both target jobs for storage commit `d2b0dc805b11316802fceb71a735626a6981668e`; PR #8 was integrated after those checks.

Hosted CI [46055762128](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46055762128) passed host and both target jobs for coordination head `1783e30fb957c50f60a8a88528f2c5f67ec07adb`; PR #9 was integrated after those checks.

## Static native authentication worker

Implemented a firmware-lifetime static FreeRTOS task with one request and one result item, exclusive owner admission through result collection, consumed caller/backing-buffer cleanup, actual existing KDF execution and nonblocking polling. Disconnect/timeout cannot cancel/free running work. Queue/startup failures and mismatched completion IDs close the adapter; cross-task fault reporting is atomic. Boot creates the worker blocked after the primitive check; no request, account/session, listener, flash write or GPIO action is added. See AUTH_WORKER.md/ADR-018.

Resource evidence from native ELF symbols: 8192-byte task stack; request backing buffer 192 bytes; result backing buffer 56 bytes; two queue controls of 84 bytes each. Task control is 100 bytes on ESP32 and 96 on C3. Those named static buffers/controls total 8708/8704 bytes, excluding small handles/state/alignment and crypto-library resources. This is linked static size, not measured stack/heap high-water or a runtime latency result.

Native scheduling, watchdog/priority behavior, KDF duration/crypto lock contention and real FreeRTOS execution remain NOT RUN. The host task/queue shim is test-only; native entropy, live owner polling/facade and session-bound password candidate workflow remain incomplete. No hardware was opened, flashed or provisioned. R16 records final-review items.

Actual worker validation: scripts/test-host.sh passed 16/16 CTest cases under ASan/UBSan and strict warnings (about 88 seconds, including two real worker KDFs and the separate real-auth KDF tests). After clarifying start's error status for an already-faulted worker, the two queue-fault cases passed again with the rebuilt final adapter. Startup input/output/task creation failures, runtime queue faults, queued/uncollected admission, caller/consumed-buffer cleanup, independently computed public-fixture output, late revoked/timed-out completion and mismatched IDs are covered. The initial host build rejected a string-literal assertion under strict warnings; it was corrected without relaxing warnings.

Final pinned ESP32/C3 builds pass with the worker start call linked: app images 0x35990 (219536) and 0x37cc0 (228544) bytes, each in a 0x1d0000 slot. Native compile/link and ELF size inspection are not evidence of executed startup, FreeRTOS scheduling or cryptographic performance. Markdown links, mandatory acknowledgement preservation and whitespace checks pass.

Final corrected normal builds (lab code OFF): esp32: 777936 bytes, SHA256 438eaede002839103c11583cc34b3ee28b4e3678a951ae4561c078fd5c25747b; esp32c3: 813936 bytes, SHA256 7e44ac9e3c5803425fe2fd9c3a48b5330c6a22803ee5605bf609913e7f3112ff. The ESP32-C3 image was installed on the authorized SuperMini after removal of the synthetic test account. These hashes supersede the first forced-auth upload; no new firmware release is published.


Final normal images for the Touch diagnostic increment: C3 `1263520` bytes, SHA256 `11007b5c34d022b81c1a1df72d2e6fb8aa58eedd3bdce7750a60c5783bbb709b`; ESP32 `1184976` bytes, SHA256 `0c89573906d3ce1df0e047e426713240dd3300d9bd571cfca7439222c4e192f2`. Both built without warnings/errors and with HTTP/BLE lab options OFF. C3 component source snapshot matched local files before flashing; esptool verified normal image writes without backups or settings erase. Final normal serial boot confirmed BLE/web ready, no lab test execution and no observed boot fault during the short observation. This is not long-run/hardware pairing/STA/relay proof.
