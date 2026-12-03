# Open points for the first beta

Use the [roadmap](ROADMAP.md) for priorities and acceptance criteria. This register records the remaining dependencies and where to pick up each investigation. Earlier tracking and resolved items are preserved in Git at `7827276:docs/OPEN_QUESTIONS.md` and in the [pre-V1 register](history/PRE_V1_OPEN_QUESTIONS.md).

## Software and distribution work

| Open point | Next evidence or decision |
| --- | --- |
| Candidate acceptance and delivery (V1-25) | The private CI bundle at `7bc077c` passes download verification. Record the exact-candidate hardware results, then verify access to the approved binary, source and notice downloads with a recipient account. |
| Distribution review (V1-7, V1-12, V1-25) | Before distribution, review the deferred vendor questions for the proposed artifacts, retain exact final link evidence and verify the source and notice payload. Confirm the private reporting contact and obtain maintainer approval of the artifact, audience and channel. [Distribution gates](DISTRIBUTION.md#remaining-release-gates) |
| Intermittent setup and event handling reports (V1-5, V1-11, V1-23) | The MQTT manual race is fixed and covered by deterministic regression. Earlier rapid-event losses and BLE discovery/connection issues lack all the traces needed to identify a cause. Collect nonsecret counters on the exact candidate if these failures recur. [MQTT investigation](MQTT_RUNTIME_INVESTIGATION.md) · [Touch investigation](TOUCH_STABILITY_INVESTIGATION.md) |
| HTTP notification variables (ADR-038) | Consolidated Phase A implements the five definitive variables (`${event_id}`, `${credential}`, `${keypad}`, `${method}`, `${timestamp}`), backslash escaping, Text/JSON escaping modes and dynamic HTTP custom header values across HTTP and MQTT. `${decision}` and `${reason}` belong to Phase B (Access Schedules & Conditional Actions). [HTTP Request contract](API_CONTRACTS.md#http-request-and-payload-templates) |

## Hardware and observations

| Open point | Next evidence or dependency |
| --- | --- |
| Fresh install and recovery (V1-2, V1-4, V1-15, V1-25) | Use a spare compatible board per chip to prove the Web Serial path, AP-to-STA first use and bad-network recovery. Bench OTA on configured devices already preserves access revision and paired references on both targets. |
| ESP32-S3 acceptance | Use an isolated board with compatible flash to verify boot, actual GPIO and console reservations, Wi-Fi/BLE coexistence, Touch events, OTA/rollback and heap headroom under load. [Build-only qualification](ESP32_S3_QUALIFICATION.md) |
| ESP32-C6 acceptance | Confirm module pin exposure, boot and both console reservations on an isolated board. Verify Wi-Fi/BLE coexistence, Touch association and concurrent links, OTA/rollback and heap headroom under load. [Build-only qualification](ESP32_C6_QUALIFICATION.md) |
| ESP32-C5 acceptance | On an isolated board, verify boot, GPIO and console reservations, 2.4 GHz and 5 GHz Wi-Fi behavior with BLE, Touch association, OTA/rollback and heap headroom under load. [Build-only qualification](ESP32_C5_QUALIFICATION.md) |
| Relay and offline acceptance (V1-6, V1-8, V1-23, V1-28) | Use isolated wiring/load to measure startup/reset levels, confirm polarity and verify local timing and action outcomes during network and broker faults. The existing templates and software report capability and commanded state. |
| MQTT runtime after the fix (V1-11) | Confirm physical Manual Test and keypad-triggered sends on the Relay with its saved broker. The board rejoined MQTT after the corrected OTA. The C3 bench board had no broker configured during the investigation. |
| Credential methods and lifecycle (V1-5, V1-9, V1-16, V1-23, V1-26) | Record Touch firmware/model and fresh PIN, NFC, Lock and fingerprint outcomes for the candidate. Verify revoke/revalidation after credential reuse or reset and controlled removal/reassociation on a spare association. A working pairing need not be erased to exercise this. |
| Multiple keypads (V1-21) | Obtain a second compatible Touch for interleaved connections/credentials, concurrent operation and recovery with a first device configured. Four stored associations and three links are implementation limits. |
| Peak resources and interrupted persistence (V1-11, V1-24, V1-27, V1-29–31) | Exercise populated profiles during normal UI, setup and edits. Measure boot minimum and largest block. Test compact restore on a compatible replacement and verify access/history across selected power interruption/rollback cases. Earlier mismatches and their known fixes remain in [firmware stability](FIRMWARE_STABILITY.md#baseline-before-updates) and the [implementation evidence](IMPLEMENTATION_STATUS.md). |
| Restricted network and clock | Verify LAN NTP synchronization before SwitchBot login, NTP unavailability and recovery, and login with only the documented outbound destinations permitted. [Configurable NTP evidence](IMPLEMENTATION_STATUS.md#configurable-ntp) |
| HTTP action resources (ADR-038) | The 6,144-byte worker stack left 1,920 bytes after a verified TLS handshake in a standalone C3 QEMU bench without Wi-Fi, BLE or MQTT. Xtensa ESP32 stack use is unmeasured. On both bench boards, measure stack headroom, free heap, minimum and largest block during short and maximum configured HTTPS requests with BLE, MQTT over TLS, SwitchBot login and configuration edits active, using a harmless synthetic endpoint. [Measurements](HTTP_ACTION_RESOURCES.md#remaining-hardware-acceptance) |

## Deferred or settled

- The vendor licensing investigation is closed. SKAC remains GPL-3.0-only, with verified third-party notices preserved. Remaining uncertainty is for distribution review. Reopen the investigation only on concrete new evidence or explicit maintainer request. [ADR-035](DECISIONS.md#adr-035--retain-gpl-30-only-and-close-the-vendor-licensing-investigation)
- Physical keypad credential management stays in the SwitchBot app. The experimental read work remains technically inconclusive and outside current scope. Enhanced fingerprint IDs remain distinct local mappings. [Scope and research](KEYPAD_MAINTENANCE.md)
- The manufacturer-native verification limits, unconfirmed authoritative reference branch and absence of detected bridge licensing remain documented. Use established, independently implemented facts. Reopen licensing only for a proposed import and revisit protocol observations when new evidence affects the release scope. [Protocol research](PROTOCOL_RESEARCH.md) · [Provenance](PROVENANCE.md)
- The 4 MB layout and ADR-033 configuration domains are settled for the first candidate. Advanced owner/bootstrap and transport hardening retain their historical records. Home Assistant remains deferred. [Decisions](DECISIONS.md) · [Roadmap](ROADMAP.md)
