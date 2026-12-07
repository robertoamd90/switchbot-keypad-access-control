# SKAC roadmap

This is the single official roadmap. Work proceeds in the numbered order below unless a stage says it can run in parallel.

The release candidate starts with ESP32 and ESP32-C3 on the existing `4m-dev-v2` layout. [Implementation status](IMPLEMENTATION_STATUS.md) records the current feature and evidence baseline. The [open points](OPEN_QUESTIONS.md) track dependencies and unresolved results. The historical [M0–M9 roadmap](history/PRE_V1_ROADMAP.md) and [V1 recovery plan](V1_RECOVERY_PLAN.md) retain the earlier development order. ADR-019 governs V1 scope. ADR-033 governs configuration. ADR-040 governs resources and the Phase B entry gate.

Current builds run on two bench boards. The validated firmware branch and the generated local installer are starting points for packaging. Distribution still requires evidence for the build being offered, clear support boundaries and maintainer authorization.

## 1. Produce a repeatable private candidate package

**Implemented.** The [private candidate tooling](DEVELOPMENT.md#private-beta-candidate) builds both chips from one clean commit using the pinned SDK and dependency locks. It checks revision, target, version, chip/flash headers, offsets, image digests, partition layout and slot fit before assembling the installer.

Keep two explicit installation paths. A fresh Web Serial install uses the chip manifest and the complete reviewed flash parts. An existing compatible controller uses the chip-specific application-only OTA image. Give both unambiguous filenames, checksums and instructions. Include the source revision, both image digests, build inputs and release notes with the bundle.

**Exit evidence.** The private validation workflow verifies the two-chip installer and uploads a candidate for the tested commit. Regression tests cover corruption, mixed revisions and stale inputs. Browser checks cover manifest downloads and error states. The candidate artifact is the input to isolated hardware acceptance.

## 2. Stabilize firmware resources

**Closed on 2026-12-05 by maintainer decision, with recorded residual issues.** See the [closure and residual register](RESOURCE_PLAN.md#closure-and-residual-issues) under [ADR-040](DECISIONS.md#adr-040--deterministic-resource-model-and-stabilization-before-phase-b).
- **Realistic profile:** passes on the ESP32 and on the C3 with MQTT disabled. The C3 with MQTT enabled keeps every function but misses the heap criteria (R1).
- **S3:** S3.1 moved into Phase B; S3.2 excluded. The declared capacities stay fixed and full capacity is the design point.

1. **S0.** Establish the measurement baseline.
2. **S1.** Make targeted low-risk changes: refresh events without re-reading configuration, admit heavy operations explicitly, and remove the unused MQTT subscription registry.
3. **S2.** Stream size-proportional responses in bounded sections.
4. **S3.** Apply the reserve measures, only if their trigger applies.

Each increment is installed with application-only OTA, preserves settings and can be rolled back.

**Exit evidence.** The plan's acceptance scenario passes on ESP32 and C3 at the same commit. The candidate for stage 3 is built from that commit with the stage 1 tooling.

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

## 4. Complete distribution review and obtain authorization

**Software review recorded.** The [distribution review](DISTRIBUTION.md) links the linked-image and browser dependency inventories, notices, source requirements and delimited release gates. The [candidate notes](BETA_CANDIDATE_7BC077C.md) and [quickstart](BETA_QUICKSTART.md) cover verification, installation, recovery and known limits for `7bc077c`. The [private reporting procedure](SECURITY.md#private-vulnerability-reporting) uses the direct contact supplied at onboarding.

**Licensing status.** [ADR-035](DECISIONS.md#adr-035--retain-gpl-30-only-and-close-the-vendor-licensing-investigation) closes the current investigation. The recorded vendor uncertainty is deferred to distribution review. Development and private validation continue.

**Exit evidence.** Before distribution, review the deferred items for the proposed artifacts, verify the matching source and notice download, record exact-candidate hardware acceptance and confirm private reporting. The maintainer records authorization for the audience, channel and artifacts.

## 5. Phase B — Access Schedules & Conditional Actions

**Current stage.** Follow the [Phase B design](PHASE_B_DESIGN.md) under [ADR-041](DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract). It covers:
- access schedules;
- per-action conditions (always / OK / KO) on credential assignments (Lock stays OK only);
- the `${decision}` and `${reason}` variables;
- single-use credentials (maintainer request, 2026-12-06);
- the action-engine contract: caller-sized plan buffers, Manual Test without heap, compact rules and the network deadline fix.

It does not wait for stage 4. B1 and B2a are accepted; B3–B5 and single use form the Phase B candidate of 2026-12-06, host-, browser- and bench-verified with synthetic items, awaiting the physical acceptance (B6) (B2b was dropped by ADR-042: new persistent fields land with the feature that uses them). Until the first public release, persisted formats carry no backward-compatibility obligation ([ADR-042](DECISIONS.md#adr-042--no-backward-compatibility-before-the-first-public-release)); from that release on, compatibility is a requirement. Physical acceptance is one campaign (B6) on both targets.

**Budget.** Net static RAM delta ≤ 0 B per target against `af36917` (measured: B1/B2a −1,824/−1,312 B, Phase B candidate +328/+344 B), no heap in the local path. Functional decisions D1–D5 are resolved.

**Exit evidence.** Both acceptance profiles re-run on both targets with Phase B features populated, plus the keypad, schedule and condition checks in B6.

## 6. Qualify additional SoCs separately

ESP32-S3, ESP32-C6 and ESP32-C5 have build and image checks with the pinned SDK and shared `4m-dev-v2` layout. The [private qualification installer](DEVELOPMENT.md#private-qualification-installer) includes all five targets for bench acceptance. **Maintainer decision (2026-12-07):** releases ship the five-target installer and OTA images, so volunteers can test S3, C6 and C5. Those chips stay marked build-qualified until isolated board and keypad acceptance, including the resource acceptance scenario, is recorded. Board pin maps remain runtime templates. [ESP32-S3](ESP32_S3_QUALIFICATION.md) · [ESP32-C6](ESP32_C6_QUALIFICATION.md) · [ESP32-C5](ESP32_C5_QUALIFICATION.md)

Home Assistant is deferred. Physical keypad credential management stays in the SwitchBot app under [ADR-034](DECISIONS.md#adr-034--physical-credential-management-stays-in-the-switchbot-app).
