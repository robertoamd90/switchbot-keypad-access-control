# Roadmap to the first distributable beta

The release candidate starts with ESP32 and ESP32-C3 on the existing `4m-dev-v2` layout. [Implementation status](IMPLEMENTATION_STATUS.md) records the current feature and evidence baseline. The [open points](OPEN_QUESTIONS.md) track dependencies and unresolved results. The historical [M0–M9 roadmap](history/PRE_V1_ROADMAP.md) and [V1 recovery plan](V1_RECOVERY_PLAN.md) retain the earlier development order. ADR-019 governs V1 scope. ADR-033 governs configuration.

Current builds run on two bench boards. The validated firmware branch and the generated local installer are starting points for packaging. Distribution still requires evidence for the build being offered, clear support boundaries and maintainer authorization.

## 1. Produce a repeatable private candidate package

**Implemented.** The [private candidate tooling](DEVELOPMENT.md#private-beta-candidate) builds both chips from one clean commit using the pinned SDK and dependency locks. It checks revision, target, version, chip/flash headers, offsets, image digests, partition layout and slot fit before assembling the installer.

Keep two explicit installation paths. A fresh Web Serial install uses the chip manifest and the complete reviewed flash parts. An existing compatible controller uses the chip-specific application-only OTA image. Give both unambiguous filenames, checksums and instructions. Include the source revision, both image digests, build inputs and release notes with the bundle.

**Exit evidence.** The private validation workflow verifies the two-chip installer and uploads a candidate for the tested commit. Regression tests cover corruption, mixed revisions and stale inputs. Browser checks cover manifest downloads and error states. The candidate artifact is the input to isolated hardware acceptance.

## 2. Accept that same candidate on isolated hardware

**Hardware work.** Start preparing a spare compatible board for each chip and an isolated relay test load alongside packaging. Capture target, flash size, PCB revision, wiring, keypad model/firmware and running ELF digest. Record successes, failures and limitations against the following checks.

| Check | Evidence needed |
| --- | --- |
| Fresh install and recovery | Browser Web Serial selects the right chip and boots a spare board. Walk first-use AP, Wi-Fi save/reboot and recovery with a failed STA configuration. Exercise optional auth where used. Record separate evidence for initial flash and application OTA. |
| Update and configuration | On both targets, verify application-only OTA, validated alternate slot and retention of supported settings and associations. Exercise invalid/interrupted upload and rollback on a spare. Review compact backup/restore, incompatible restores and practical power interruption of settings/history. |
| Local access | On an isolated load, verify an enabled saved mapping executes only the assigned output and disabled/unknown/invalid events leave it inactive. Measure inactive startup/reset levels, polarity and ON/OFF/TOGGLE/PULSE behavior for the board and wiring being claimed. Verify local operation with broker, Wi-Fi/router and internet unavailable. |
| MQTT and resources | On the Relay AC X2, repeat saved MQTT Manual Test and keypad-triggered MQTT after the race fix. Correlate history, submitted/dropped counters and the isolated consumer result. Recheck disconnect/reconnect, local GPIO independence, association and settings edits with an ordinary browser/SSE workload and populated settings. Record free heap, largest block, boot minimum and uptime. |
| Supported methods and device count | Record observed fingerprint, PIN, NFC and Lock behavior for each method advertised. Verify revoke/revalidation after authorized keypad changes. Use a second compatible Touch for concurrent sessions, reconnect and source isolation before advertising physical multi-keypad support. |

Treat supported limits as software bounds until their populated hardware workload has been run. Explicitly document any unvalidated scenario and limit the beta claims to the evidence approved for that package. Existing successful bench tests remain useful evidence. The first beta acceptance record identifies the exact candidate and tested combinations.

## 3. Complete distribution review and obtain authorization

**Software review recorded.** The [distribution review](DISTRIBUTION.md) links the linked-image and browser dependency inventories, notices, source requirements and delimited release gates. The [candidate notes](BETA_CANDIDATE_7BC077C.md) and [quickstart](BETA_QUICKSTART.md) cover verification, installation, recovery and known limits for `7bc077c`. The [private reporting procedure](SECURITY.md#private-vulnerability-reporting) uses the direct contact supplied at onboarding.

**Licensing status.** [ADR-035](DECISIONS.md#adr-035--retain-gpl-30-only-and-close-the-vendor-licensing-investigation) closes the current investigation. The recorded vendor uncertainty is deferred to distribution review. Development and private validation continue.

**Exit evidence.** Before distribution, review the deferred items for the proposed artifacts, verify the matching source and notice download, record exact-candidate hardware acceptance and confirm private reporting. The maintainer records authorization for the audience, channel and artifacts.

## 4. Qualify additional SoCs separately

ESP32-S3 and ESP32-C6 are follow-up candidates. Start after the two current targets have a repeatable package and acceptance procedure. For each additional target, verify the pinned SDK and BLE support, flash/partition fit, pin/reservation behavior and resource margin. Then add a CI build and installer manifest entry for a reviewed layout, followed by isolated hardware acceptance. A different board pin map uses a runtime template. Keep the first beta package and its validation independent of these additional targets.

Home Assistant is deferred. Physical keypad credential management stays in the SwitchBot app under [ADR-034](DECISIONS.md#adr-034--physical-credential-management-stays-in-the-switchbot-app).
