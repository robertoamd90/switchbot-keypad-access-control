# Roadmap to the first distributable beta

The release candidate starts with ESP32 and ESP32-C3 on the existing `4m-dev-v2` layout. [Implementation status](IMPLEMENTATION_STATUS.md) records the current feature and evidence baseline. The [open points](OPEN_QUESTIONS.md) track dependencies and unresolved results. The historical [M0–M9 roadmap](history/PRE_V1_ROADMAP.md) and [V1 recovery plan](V1_RECOVERY_PLAN.md) retain the earlier development order. ADR-019 governs V1 scope. ADR-033 governs configuration.

Current builds run on two bench boards. The validated firmware branch and the generated local installer are starting points for packaging. Distribution still requires evidence for the build being offered, clear support boundaries and maintainer authorization.

## 1. Produce a repeatable private candidate package

**Software work.** Start here. Build both target images from one clean commit using the pinned SDK and dependency locks. Make the package identify the exact source revision, target, flash layout and firmware version. Check that the input builds share the same source revision, since the current common version string can also match builds made from different commits. Verify target/image identity, the expected part offsets and digests, the DIO/4 MB profile, slot fit and normal build options before bundling.

Keep two explicit installation paths. A fresh Web Serial install uses the chip manifest and the complete reviewed flash parts. An existing compatible controller uses the chip-specific application-only OTA image. Give both unambiguous filenames, checksums and instructions. Include the source revision, both image digests, build inputs and release notes with the bundle.

**Exit evidence.** One local or private CI packaging run produces a self-consistent bundle for both chips. Check that manifest URLs resolve, corruption or mixed revisions fail the package check, and browser error states explain unsupported chips and missing artifacts. The current CI builds and tests. Release packaging and hosting remain separate.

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

**Release preparation.** Choose the installer hosting and the way users receive the OTA files. The current installer uses a pinned CDN component and has been served locally. Verify the approved hosting path, Web Serial requirements, troubleshooting and recovery instructions. Define how a user checks the installed image and artifact integrity. Local administration HTTP and OTA publisher authentication limitations belong in the release notes.

Complete the linked binary and installer dependency inventory, third-party notices, matching source/build materials and private vulnerability-reporting contact under the project [licensing](../LICENSE_POLICY.md) and [security](SECURITY.md) policies. Review the intended beta audience, documented limits, keypad verification residual risk and electrical safety with the maintainer. The review grants no automatic production or public distribution permission. Publish only after explicit authorization for the audience, channel and artifacts.

**Exit evidence.** One reviewed candidate, installer/OTA files, checksums and source reference agree and the quickstart covers both paths. Hardware results, release notes, known limitations and the security/licensing checklist are linked from the candidate. A maintainer decision records the authorized distribution scope.

## 4. Qualify additional SoCs separately

ESP32-S3 and ESP32-C6 are follow-up candidates. Start after the two current targets have a repeatable package and acceptance procedure. For each additional target, verify the pinned SDK and BLE support, flash/partition fit, pin/reservation behavior and resource margin. Then add a CI build and installer manifest entry for a reviewed layout, followed by isolated hardware acceptance. A different board pin map uses a runtime template. Keep the first beta package and its validation independent of these additional targets.

Home Assistant is deferred. Physical keypad credential management stays in the SwitchBot app under [ADR-034](DECISIONS.md#adr-034--physical-credential-management-stays-in-the-switchbot-app).
