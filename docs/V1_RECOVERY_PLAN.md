# V1 recovery plan

This is the preserved recovery/reuse record. ADR-025/026, IMPLEMENTATION_STATUS.md and ROADMAP.md describe the current integrated prototype and next acceptance work; do not restart the historical first implementation task below.

Current maintainer correction and subsequent continuation authorization govern this plan (ADR-019). Documentation recovery first; then small autonomous implementation increments, private commits/pushes/PRs. No public release, visibility change or production deployment. No firmware was changed during the documentation review.

## Evidence and what went wrong

Worktree was clean on feat/native-auth-worker, HEAD `5e106697d17c9b3ca557bbbfba124186320045b2`. Cached origin/main is `2afd8f2377a4aaa870a2ae554368a7c6697e16da`. Read-only GitHub inspection confirmed PR #9 merged, PR #10 open/unmerged, repository private/main. No branches/history were changed during review. The attempted new RNG branch before correction was not created after an approval-service quota failure; no random-service firmware exists.

The project produced tested useful local primitives, but still has no Wi-Fi/AP, web administration or Touch interoperability. It made HTTPS/certificate/USB ownership/encrypted-store prerequisites and a custom session/KDF/worker program the critical path. BBB was treated mainly as inspiration. Manufacturer protocol limitations were mixed with gates on development. These priorities are superseded; previous test evidence is preserved, not treated as product completion.

## Existing work disposition

| Component/work | Classification | V1 treatment |
| --- | --- | --- |
| skac_hardware | Essential | Preserve target capability/conflict/reservation checks; add runtime UI/module settings when integrating outputs, no board builds |
| skac_access registry/planner | Essential, targeted simplification | Reuse bounded credentials/rules/ordering; explicitly adapt current AUTHENTICATED_FRESH-only admission for supported native evidence at relay integration, never forge a stronger verdict |
| skac_executor | Essential | Reuse pulse/state/fault semantics; connect native GPIO after diagnostic Touch prototype, keep network out of local action path |
| skac_console BBB adaptation | Essential | Preserve licensed fixed-message ring; reuse BBB SSE/UI plumbing with redaction rather than replace the ring |
| skac_config / skac_store | Reusable with simplification | Keep existing nonsecret hardware codec/recoverable writes and tests; use BBB component settings helpers for Wi-Fi/auth/MQTT rather than force everything through a new global schema |
| skac_crypto | Reusable with simplification | Retain correct library helpers/tests useful to the protocol. Existing PBKDF2 policy/startup KAT is not a gate to AP/UI; use IDF crypto for actual supported protocol verification, no new RNG framework |
| skac_auth | Optional future | Retain branch/source/tests as evidence; do not use custom sessions/grants/600000-iteration policy as V1 prerequisite. Prefer adapted BBB authentication |
| skac_owner_store, owner coordinator, encrypted NVS adapter | Optional future | Do not require protected keys/flash encryption to configure V1. Ordinary NVS with redacted interfaces and documented physical risks is permitted; preserve code/history without wiring it into V1 startup |
| Native authentication worker / PR #10 | Unnecessary complexity for default V1 | Reviewed: 8 KiB static stack plus controls, no live admin service. Hold unmerged; exclude its startup requirement from the future V1 branch. Do not delete its branch or revert unrelated main work |
| HTTPS/certificates/custom USB ownership proposals | Excluded from V1 | Planning only, no functioning subsystem to remove. Historical/deferred documents cannot impose these gates |
| Pinned SDK, build isolation, host tests/private CI | Essential | Keep known SDK/build tools; focused verification for changed code, no broad upgrades or full builds for docs |

No firmware removal/revert occurred in this review. Future implementation should branch from main and carry the reviewed documentation without unintentionally importing PR #10. Main already contains owner/auth research; changing startup composition is a small explicit code change, not history rewriting.

## Concrete BBB reuse inventory

All paths below are relative to robertoamd90/blu-button-bridge at `bf5822b2f4822e2722da7d9a2818482e5dfdd87b`, already pinned and inspected. Preserve root GPL terms and applicable file/transitive notices at import; inventory authorizations in PROVENANCE.md. No blanket approval for unknown dependency/assets is inferred.

| Actual source files | Reuse and necessary adaptation |
| --- | --- |
| components/wifi_manager/wifi_manager.c, include/wifi_manager.h, CMakeLists.txt | Reuse AP/STA, reconnect, DNS/captive/handoff and NVS settings. Remove gpio_manager boot-button dependency and ble_access_scan_stop/start in AP lifecycle; those violate optional-button and standalone BLE requirements |
| components/web_manager/web_manager.c, include/web_manager.h, CMakeLists.txt, idf_component.yml | Reuse HTTP serving, relevant Wi-Fi/status/auth handlers and embedded asset mechanism. Trim BBB button-device/GPIO/board routes and cross-dependencies rather than rewrite the server |
| components/web_manager/index.html, wifi-handoff.html, console.html | Reuse layout, forms, handoff and console. Initially retain setup/Wi-Fi/status only; later replace button inventory with Touch/credential/rule forms. Omit secrets from responses/exports and escape labels |
| components/auth_manager/auth_manager.c, include/auth_manager.h, CMakeLists.txt | Reuse local verification/settings API and web Basic-auth integration. Retain optional/default-off auth, enforce it only when enabled and redact verifier export. Document unsalted SHA256/HTTP limitations; do not begin a new session/security platform |
| components/mqtt_manager/mqtt_manager.c, include/mqtt_manager.h, CMakeLists.txt, idf_component.yml | Reuse broker lifecycle/settings/publish path; ensure bounded nonblocking optional output and no inbound authorization dependency |
| components/console_manager/console_manager.c, include/console_manager.h; web_manager SSE handlers/console.html | Existing skac_console already audited/adapted. Reuse SSE/rendering with auth/client limits; do not reintroduce global confidential log capture |
| Per-component NVS/config/backup functions in wifi_manager.c, auth_manager.c, mqtt_manager.c, web_manager.c | Reuse settings management; no separate BBB config_manager exists at this pin. Remove secret/verifier export and global nvs_flash_erase reset/error patterns; do not replace useful SKAC hardware persistence |
| components/ota_manager/ota_manager.c, include/ota_manager.h, include/ota_release_profile.h, CMakeLists.txt | Reuse transfer/update/status/recovery infrastructure later. Replace generated board-profile dependency with SoC/layout compatibility; no board-pin variants |
| scripts/package-release.sh, scripts/generate_ota_release_profile_c.py, scripts/idf-target.sh, scripts/boards-lib.sh; site/index.html; .github/workflows/pages.yml | Reuse packaging/installer/build concepts and actual tools, adapting board identity to SoC/layout and SKAC names/assets. Keep existing private validation workflow; Pages/public release remain disabled without separate approval |

A full rewrite is not planned for any BBB service. Necessary new code is the independent Touch protocol (BBB ble_access handles a different device; bridge source is unlicensed), Touch credential/rule UI and board-agnostic GPIO adaptation. Existing SKAC implementations already cover much of the latter. Concrete incompatible behaviors justify local edits, not wholesale rewrites.

## Short path and acceptance

1. **V1-A: BBB AP/web/Wi-Fi/auth.** Boot to configuration AP, open a small embedded page, set Wi-Fi and optional authentication, persist/reconnect after reboot and recover from bad STA credentials. Configured unauthenticated requests deny; no secret echo; no outputs. Compile ESP32/C3, then demonstrate on authorized named lab hardware.
2. **V1-B: Touch diagnostic prototype.** Independent association/available GCM checks; repeatably display a supported method/reference in the local UI with configured optional authentication enforced, reconnect and reject bad authentication/malformed frames. Diagnostic sink only. This completes the earliest useful end-to-end prototype; no finished relay platform required first.
3. **V1-B2: early multi-keypad foundation.** Before mature rule integration, use per-peer keys/sessions/generations and scoped events/credentials/Lock rules with a shared policy. Four associations/three links are current software bounds; second-device physical validation remains pending. Enhanced references may share an action manually; grouping/cloud import is not required.
4. **V1-C: local access.** Learning/names, runtime validated GPIO/polarity and existing rules/executor. Unknown/disabled/invalid inputs deny. Verify isolated relay pulses and operation with all network services absent; explicitly handle native verification assurance before actuation.
5. **V1-D: appliance finish.** MQTT → diagnostics/history → OTA/browser installer → final hardware/outage/power/upgrade checks. Existing ROADMAP.md gives measurable exits. HA deferred; public distribution/production remain separate decisions.

## Genuine blockers and maintainer evidence

- Physical proof needs an authorized non-production ESP32/C3 module/flash specification, Touch model/firmware and pairing/reset state. At recovery review no hardware had been accessed; subsequently the maintainer explicitly authorized the connected C3 SuperMini, now identified and flashed. Touch identity/hardware remains needed. GPIO proof later also needs relay wiring/polarity and an isolated load.
- Authoritative GCM branch is unconfirmed; existing comparisons remain usable, with focused branch only a documented research candidate. Confirm branch/capture authority before claiming it authoritative, not before AP/web work.
- Bridge/fork license absence blocks importing affected expression/tests/assets. Independent implementation from facts and audited GPL BBB reuse continue. Rights for separable maintainer contributions require actual evidence.
- Provisioning/account/cloud and credential identifier lifecycle remain observational unknowns. Do not promise cloud-free setup or slot stability. Manufacturer tag/nonce limits are documented intrinsic concerns, not a task to redesign the device.
- Current planner rejects LIMITED_NATIVE. Adaptation is needed before real local authorization; this does not block association/diagnostic events. Keep available checks intact and disclose residual deployment risk.
- Missing permissions or quota block only dependent operations. Preserve concrete local work and report them; do not bypass approval. AP/web code work does not require protocol hardware evidence.

## First implementation task selected by recovery

Create a focused V1-A increment from main: adapt the pinned BBB wifi_manager and the smallest web_manager/index.html/wifi-handoff/auth_manager subset needed for configuration AP, local HTTP with optional authentication, status and Wi-Fi save/reconnect. Remove BLE scan stop/start and board/button bindings from those copied paths; record GPL files/notices/dependencies. Keep relays unassigned. Make optional owner-store/worker gates unnecessary in the composition root, preserving their source/history. Add only the needed existing managed dependencies, no SDK upgrade. Validate secret redaction, configured auth denial, AP-only first setup, bad Wi-Fi recovery and reboot persistence with focused tests; compile both targets. Record hardware tests as pending until authorized devices are available. Do not bundle MQTT, protocol implementation, OTA, a new auth/RNG framework or installer.

## Implementation follow-through

The subsequent V1-A increment implements the selected BBB AP/web/auth subset; main no longer depends on advanced security services. ESP32/C3 builds, 14 host cases and C3 clean boot/AP/DHCP/server startup pass (IMPLEMENTATION_STATUS.md). No Mac Wi-Fi/VPN change is permitted. Remaining immediate validation is live browser/admin/Wi-Fi persistence/recovery from a separate client; next product code is the independent Touch diagnostic prototype, with hardware/branch uncertainty kept explicit. The earlier review's clean-tree/no-firmware statements describe that review point, not a claim that development stopped there.


Current follow-through: V1-B source is implemented provisionally (ADR-022); real GCM/scan checks pass on the C3 and synthetic account/protocol/UI tests pass. The BBB handoff page is now directly reused. The exact next acceptance task is real Touch association and recognized credential display using BETA_QUICKSTART.md; no physical compatibility claim yet. V1-C remains after this diagnostic proof.


ADR-023 follow-through: the maintainer rejected the flat manual-SSID/combined association form. Restore actual BBB navigation/status/card/theme and Wi-Fi/AP interactions as minimum required UX. Guided association independently follows account → named nearby account devices with visible model/family/MAC → progress/errors → credential test. Native Wi-Fi scan and browser/host cases pass. This corrects implementation quality without removing any accepted V1 capability; remaining hardware/account proof stays explicit.
