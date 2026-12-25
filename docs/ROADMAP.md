# SKAC roadmap

The single official roadmap. Status on 2026-12-18: [v0.1.0-beta.5](releases/v0.1.0-beta.5.md) is released for five chips, the [web installer](https://robertoamd90.github.io/switchbot-keypad-access-control/) runs on GitHub Pages and the repository is public. Stages 1, 2 and 5 are done; 3, 4 and 6 are open. What works today: [implementation status](IMPLEMENTATION_STATUS.md). Unresolved items: [open points](OPEN_QUESTIONS.md). ADR-019 governs V1 scope, ADR-033 configuration, ADR-040 resources, ADR-041 Phase B, ADR-042 persistence compatibility, ADR-043 installer delivery, ADR-044 setup AP exposure and ADR-045 access profiles.

## 1. Produce a repeatable candidate package

**Done.** One clean commit builds all five chips with the pinned SDK and dependency locks. The packager checks revision, target, version, chip and flash headers, offsets, digests, partition layout and slot fit. A release carries a full image and an application-only OTA image per chip; publishing it rebuilds and verifies the web installer from those ten files ([ADR-043](DECISIONS.md#adr-043--the-web-installer-is-a-github-pages-site-built-from-each-release), [procedure](DEVELOPMENT.md#release-and-web-installer)).

## 2. Stabilize firmware resources

**Closed on 2026-12-05 by maintainer decision, with recorded residual issues** ([closure](RESOURCE_PLAN.md#closure-and-residual-issues), [ADR-040](DECISIONS.md#adr-040--deterministic-resource-model-and-stabilization-before-phase-b)). The realistic profile passes on the ESP32 and on the C3 with MQTT disabled. On the C3 with MQTT the heap fragments after several cloud logins (R1, accepted as a documented limit on 2026-12-07). Declared capacities stay fixed; full capacity is the design point.

## 3. Accept that same candidate on isolated hardware

**Hardware work.** Start preparing a spare compatible board for each chip and an isolated relay test load alongside packaging. Capture target, flash size, PCB revision, wiring, keypad model/firmware and running ELF digest. Record successes, failures and limitations against the following checks.

| Check | Evidence needed |
| --- | --- |
| Fresh install and recovery | Browser Web Serial selects the right chip and boots a spare board. Walk first-use AP, Wi-Fi save/reboot and recovery with a failed STA configuration. Exercise optional auth where used. Record separate evidence for initial flash and application OTA. |
| Update and configuration | On both targets, verify application-only OTA, validated alternate slot and retention of supported settings and associations. Exercise invalid/interrupted upload and rollback on a spare. Review compact backup/restore, incompatible restores and practical power interruption of settings/history. |
| Local access | On an isolated load, verify an enabled saved mapping executes only the assigned output and disabled/unknown/invalid events leave it inactive. Measure inactive startup/reset levels, polarity and ON/OFF/TOGGLE/PULSE behavior for the board and wiring being claimed. Verify local operation with broker, Wi-Fi/router and internet unavailable. |
| MQTT and resources | On the Relay AC X2, repeat saved MQTT Manual Test and keypad-triggered MQTT after the race fix. Correlate history, submitted/dropped counters and the isolated consumer result. Recheck disconnect/reconnect, local GPIO independence, association and settings edits with an ordinary browser/SSE workload and populated settings. Record free heap, largest block, boot minimum and uptime using the [resource acceptance scenario](RESOURCE_PLAN.md#acceptance-scenario-and-criteria). |
| Supported methods and device count | Record observed fingerprint, PIN, NFC and Lock behavior for each method advertised. Verify suspension, mapping revalidation and resume after authorized keypad changes. Use a second compatible Touch for concurrent sessions, reconnect and source isolation before advertising physical multi-keypad support. |

Treat supported limits as software bounds until their populated hardware workload has been run. Explicitly document any unvalidated scenario and limit the beta claims to the evidence approved for that package. Existing successful bench tests remain useful evidence. The first beta acceptance record identifies the exact candidate and tested combinations.

## 4. Complete distribution review

**Partly done.** The [distribution review](DISTRIBUTION.md) inventories linked-image and browser dependencies, notices and source requirements. [ADR-035](DECISIONS.md#adr-035--retain-gpl-30-only-and-close-the-vendor-licensing-investigation) keeps GPL-3.0-only and closes the licensing investigation, deferring the vendor questions to distribution.

The maintainer made the repository public on 2026-12-08, so the releases and the web installer are reachable by anyone. The [release gates](DISTRIBUTION.md#remaining-release-gates) were not formally closed before that and remain open: deferred vendor licensing items, the notice and source payload for the released images and hardware acceptance of the exact release. The private reporting route is active since 2026-12-25 ([security](SECURITY.md#private-vulnerability-reporting)).

## 5. Phase B — Access Schedules & Conditional Actions

**Done.** Implemented under [ADR-041](DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract) ([design](PHASE_B_DESIGN.md)): access schedules, per-action OK/KO/ALWAYS conditions, the `${decision}` and `${reason}` variables, single-use credentials, the Lock button as a credential, keypad Suspend/Resume and the action-engine contract. Physical acceptance B6 passed on 2026-12-07 ([evidence](evidence/phase-b/README.md#physical-acceptance-b6-2026-12-07)); released in v0.1.0-beta.1. Net static RAM against `af36917` stayed within budget.

## 5a. Access profiles and Default access

**Done** under [ADR-045](DECISIONS.md#adr-045--access-profiles-and-per-keypad-default-access): shared profiles replace per-credential action lists, and each keypad gets an optional Default access profile for credentials without their own entry; saved credentials can follow it. Firmware, API, web UI and automated tests are done ([measurements](evidence/ACCESS_PROFILES_RESOURCES.md)); the bench and production controllers run it, reconfigured through the API. Released in [v0.1.0-beta.5](releases/v0.1.0-beta.5.md).

## 6. Qualify additional SoCs separately

ESP32-S3, ESP32-C6 and ESP32-C5 have build and image checks with the pinned SDK and shared `4m-dev-v2` layout. The [qualification installer](DEVELOPMENT.md#five-target-qualification-installer) includes all five targets for bench acceptance. **Maintainer decision (2026-12-07):** releases ship the five-target installer and OTA images, so volunteers can test S3, C6 and C5. Those chips stay marked build-qualified until isolated board and keypad acceptance, including the resource acceptance scenario, is recorded. Board pin maps remain runtime templates. [ESP32-S3](evidence/ESP32_S3_QUALIFICATION.md) · [ESP32-C6](evidence/ESP32_C6_QUALIFICATION.md) · [ESP32-C5](evidence/ESP32_C5_QUALIFICATION.md)

Home Assistant is deferred. Physical keypad credential management stays in the SwitchBot app under [ADR-034](DECISIONS.md#adr-034--physical-credential-management-stays-in-the-switchbot-app).
