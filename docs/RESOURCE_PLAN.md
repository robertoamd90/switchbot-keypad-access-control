# Resource stabilization plan

**Status:** **Closed on 2026-12-05 by maintainer decision, with recorded residual issues** ([closure](#closure-and-residual-issues)). Governed by [ADR-040](DECISIONS.md#adr-040--deterministic-resource-model-and-stabilization-before-phase-b). No further resource workstream is open. Phase B carries the remaining engine work under [ADR-041](DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract). Baseline `97e4715` on `feat/touch-beta`, layout `4m-dev-v2`, ESP-IDF v6.0.3.

**Goal.** Efficient, deterministic and reliable firmware at the full declared capacity, with measured headroom for Phase B. The goal is not to remove every avoidable byte. Each increment preserves features, capacities, security behavior and persistent configuration compatibility.

## Baseline facts

| Fact | Source |
| --- | --- |
| `access_settings_t` is 26,608 B on ESP32 and 17,392 B on C3. Its size comes from the declared capacities: 128/64 credentials, 132/68 rules, 32 actions and 4 associations. ADR-040 keeps them. | ELF/DWARF, independent review of `97e4715` |
| The lowest measured minimum heap on the Relay was 6,384 B. It occurred with an HTTPS action and three parallel API requests. | [Touch stability investigation](evidence/TOUCH_STABILITY_INVESTIGATION.md#concurrent-heap-exhaustion-tls--web-ui) |
| The UI re-reads the full `/api/access` view on every keypad event. Its refresh signature includes `sequence` because the view carries per-event observations. Each read captures the whole configuration into 504 B heap blocks. | `index.html` `refreshVisible`, `access_view.c` |
| Local authorization keeps its action plan on the `local-access` stack and uses no heap. | `access_manager.c` `process()` |
| SKAP and SKAH are wire formats independent of in-memory layout. Resource work therefore needs no NVS migration, and application-only OTA rollback remains possible. | `access_persist.c`, ADR-039 |
| Login session and account list staging are static by design. This avoids heap allocations during TLS. | [Firmware stability](evidence/FIRMWARE_STABILITY.md#switchbot-login-account-staging) |
| `/api/system` already reports free heap, largest free block and boot minimum. Task stack high-water marks are not exposed. | `access_manager.c` status export |

## Rules for every increment

Each increment is one reviewable change with focused host tests and builds for both targets. Install it on bench hardware by application-only OTA after reading `/api/system.running_offset`. Saved settings must be preserved. Rollback means reinstalling the previous application image by OTA. No increment changes SKAP, SKAH, NVS keys, partition layout, API field meanings or the wire protocol. Testing never activates real access actions without explicit authorization. It uses diagnostic sinks, an isolated load or a harmless synthetic HTTPS endpoint.

## S0 — Measurement baseline

No functional change.

| Item | Content |
| --- | --- |
| Diagnostics | **Implemented.** `/api/system.resources` reports the heap allocation-failure count (total, `local-access` and largest failed size), the last failing task, and the minimum unused stack of every named application and SDK task. Transient workers record their stack high-water mark on exit. |
| Host full-capacity fixture | Build the maximum profile for each target: every credential and rule slot, maximum-length labels, 32 actions including MQTT and maximum-budget HTTP requests. Measure requested heap for each serializer whose output grows with configuration or devices: access view, compact backup, keypad snapshot, access status and SSE outputs. Commit these as regression bounds. **Implemented for the access view, compact backup and outputs JSON** (`test_access_view`). The keypad snapshot and access status get bounds when S2b replaces them. |
| Device baseline | Run the [acceptance scenario](#acceptance-scenario-and-criteria) on the Relay (ESP32) and SuperMini (C3) with the current firmware. Record the result in [implementation status](IMPLEMENTATION_STATUS.md). |

**S0 results so far (host, maximum ESP32 profile, requested bytes excluding allocator overhead).** The configuration view needs 34,480 B of 504 B blocks for a 33,177 B response, and the full view needs the same capture for 51,283 B. The compact backup needs 23,552 B for 22,573 B. Eight outputs as cJSON need 10,299 B for 1,769 B. At full capacity, one configuration read therefore needs most of the measured ESP32 idle heap (about 47 KB). This confirms S2a as the main structural peak.

**Device diagnostics after application-only OTA to `ota_1` (2026-12-05).** Shortly after boot, with no keypad event, both boards report zero allocation failures. The ESP32 Relay (ELF `0c0c37e98309`) reports `local-access` 5,504 B, `httpd` 5,276 B, `tcpip` 2,076 B, `mqtt-output` 2,436 B and `nimble_host` 2,412 B unused. The SDK `ipc0`/`ipc1` tasks report 372/452 B, the IDLE tasks 972/964 B and `Tmr Svc` 1,592 B. The C3 SuperMini (ELF `774cf20e0874`) reports at least 1,196 B (IDLE) on every listed task. These values precede the acceptance scenario. Criterion 5 covers application tasks. SDK tasks with fixed SDK stacks are recorded as observations. Both boards kept their revision, counts, MQTT state and keypad association.

**Benefit:** S1 and S2 become measurable, and Phase B gets a budget. This is also the evidence required by the roadmap's MQTT and resources acceptance row.
**Regression risk:** Negligible. The change is diagnostic only.
**Dependencies:** None.
**Complexity:** Low.
**Validation:** Two device runs of the same firmware give consistent values.
**Rollback:** Application-only OTA.

## S1 — Targeted low-risk changes

| Increment | Benefit | Risk | Dependencies | Validation | Rollback |
| --- | --- | --- | --- | --- | --- |
| **S1a. Refresh events without re-reading configuration.** Serve per-event data (observations and access status) without capturing configuration. The UI requests the existing configuration-only stream when `revision` changes or after its own save. | Removes the whole-configuration capture from every keypad event. This is the main avoidable overlap with an HTTPS action. | Low. The eight-second live highlighting, the observed-credential list and output status must stay current. | S0 | Browser tests with synthetic APIs check refresh triggers. Run the device scenario. | OTA |
| **S1b. Admit heavy operations explicitly.** Check the largest free internal block against the documented need before configuration capture, restore candidate, large JSON body, SwitchBot cloud request and HTTP action TLS. If memory is short, return a retryable error (HTTP 503 with a clear message, or a failed history outcome for an action). Never apply this to the local path. | Turns exhaustion into bounded, visible and retryable failures. Phase B features inherit the same rule. | Low. A threshold that is too high causes needless refusals. Set thresholds from S0 peaks. | S0 | Fault-injection host tests. In the device scenario, refusals must be clean and a retry must succeed after the load. | OTA |
| **S1c. Remove the unused MQTT subscription registry.** `97e4715` has no `mqtt_subscribe()` callers outside the MQTT manager. Inbound MQTT returns with its first real consumer. | 1,056 B of static RAM. | Very low. | None | Host MQTT suites and both builds. Record the change to this BBB-derived file in provenance. | OTA |

**Order change (2026-12-05, technical lead).** S1b runs after S2a. S0 showed that one configuration read at full capacity needs about 34 KB on the ESP32, more than idle heap minus one TLS reserve. An admission check before S2a would therefore refuse the Actions page even at idle. S2a first bounds each operation's peak, so that S1b's thresholds can be fixed. S1a and S1c are done.

**Status.** S1a: `407dc15`, measured in [implementation status](history/IMPLEMENTATION_LOG.md#closed--resource-stabilization-adr-040). S1c: removed the registry and the dead inbound dispatch, which saves 960 B of `.dram0.bss` on each chip against `97e4715`, net of the S0 diagnostics. MQTT reconnected on the Relay after OTA.

## S2 — Size-proportional responses without full captures

S2 is planned work. S0 numbers set its acceptance bounds.

| Increment | Benefit | Risk | Dependencies | Validation | Rollback |
| --- | --- | --- | --- | --- | --- |
| **S2a. Stream configuration in bounded sections.** The access view and compact backup emit bounded sections. Each section is captured under the mutex and checked against `revision`. If `revision` changes during a response, the response is aborted and the client retries. | Heap becomes constant instead of `504 × ceil(N/496)` B, which matters most at full capacity. The mutex is still held only for bounded work. | Medium: consistency, escaping and redaction. | S1a | Output is byte-identical to the current output on the full fixture. A concurrent edit aborts the response instead of mixing revisions. The `pulse_latency` host test must still pass. | OTA |
| **S2b. Replace cJSON trees in responses that grow with devices.** Covers the keypad snapshot, access status and the SSE outputs frame. Reuse the streamed history-page writer pattern. | Several KiB per populated response, with no contiguous print buffer. | Medium: escaping and redaction. | S0 | Output is byte-identical on host fixtures. Run the device scenario. | OTA |

**S2 status (2026-12-05).**

- **S2a** is done (`6b3dcda`).
- **S2b** streams the access status, which was the largest per-read tree (about 10 KB on the device), on its own and inside the live and full views.
- **Keypad snapshot and SSE outputs frame:** these keep their cJSON trees. Instead, the keypad snapshot is serialized with TLS through the gate, like the other heavy reads (see the ADR-040 implementation note). The SSE outputs frame is built only when outputs change.
- **Also added after measurement:** the C3 caps dynamic Wi-Fi RX buffers at 12.

With these changes, the partial acceptance scenario passes criteria 1–7 on both targets. Application tasks have at least 1 KiB of unused stack. S3 reserve measures are not triggered.

## S3 — Reserve measures

**Disposition (2026-12-05).** S3.1 is not executed as a standalone increment. Its content (plan buffers, Manual Test allocation, rule compaction, stack sizing from measurement) is integrated into Phase B per ADR-041. S3.2 and any other Wi-Fi, BLE or IRAM tuning are excluded. The text below is kept as the original definition.

Reserve measures are implemented only if a target still fails the acceptance criteria after S2, or if a Phase B design needs more than the measured margin. They are applied in this order.

1. **Compact action plan and right-sized `local-access` stack.** Replace the 2,608 B plan with indices bound to the evaluated revision, about 2.3 KB less. The stack is reduced only from measured high-water marks with the largest plan. The whole plan is still validated before any effect.
2. **C3 only: Wi-Fi IRAM options.** Disable `ESP_WIFI_IRAM_OPT` and `ESP_WIFI_RX_IRAM_OPT` and measure the shared SRAM gained. Keep the change only if Wi-Fi throughput, event latency and BLE coexistence still pass the scenario.

If a target still fails after both measures, the remaining choice is a capacity or concurrent-feature limit on that target. That is a maintainer product decision.

## Disposition of the independent review

The independent review of `97e4715` (Astra, 2026-12-04) is an inventory of opportunities, not a work list.

| Review proposal | Disposition |
| --- | --- |
| Profile sized to present elements | **Rejected** (ADR-040). Full capacity remains the design point. |
| Partial profile compaction: separate network action details | **Rejected.** All 32 actions may legitimately be MQTT or HTTP, so a static saving requires a capacity limit. Large HTTP requests already use exact-size immutable storage. |
| Partial profile compaction: move credential labels to flash | **Rejected.** History snapshots and `${credential}` resolve labels when the event occurs. Moving labels would add flash reads to the event path. |
| Separate live updates from configuration | **Accepted** as S1a and S2. |
| Create MQTT worker and queue only when needed | **Rejected.** Reserving at boot is deterministic, the worst case includes MQTT, and late creation could fail under load. The unused subscription registry is removed in S1c. |
| Allocate cloud session and list only during association | **Rejected.** Static staging deliberately avoids heap during TLS. |
| Incremental parser for the cloud device list | **Rejected.** It would be a new parser for untrusted input, used by a rare attended operation. S1b and the TLS gate cover the peak. |
| Shared immutable revision, block-wise restore | **Rejected.** Restore is rare and attended. S1b makes memory failure clean. Flash staging would add wear and complexity. |
| Compact plan before stack reduction | Reserve measure S3.1. |
| Wi-Fi IRAM placement on C3 | Reserve measure S3.2. |
| Certificate bundle, UI image and NVS page descriptors | Not pursued. The first two only affect flash. NVS descriptors are SDK-owned and small. |

## Acceptance scenario and criteria

**Scenario.** Run on ESP32 and C3 from the same commit.

- Load a full-capacity profile: all credential and rule slots, maximum-length labels, and 32 actions including a GPIO pulse to a diagnostic sink or isolated load, MQTT, and maximum-budget HTTPS to a harmless synthetic endpoint.
- Connect MQTT over TLS. Keep a browser open with a keypad page and the Diagnostics SSE viewer.
- Trigger repeated keypad events that run all three action kinds. During them, run three parallel API reads, one configuration save, one SwitchBot login without pairing, and one broker disconnect/reconnect.
- Run at least 100 events over at least 30 minutes, then leave the device idle for 10 minutes.

Use a spare board, or a bench board whose configuration was backed up with maintainer authorization. Ordinary backups omit private HTTP fields, so they must be re-entered afterwards.

**Criteria.**

1. No reset, watchdog or crash. The boot ID stays unchanged.
2. Every authorized event is recorded and executes its GPIO action. No local event is dropped. The local path has zero allocation failures.
3. Minimum free internal heap since boot is at least 8 KiB. This target comes from the Touch stability investigation.
4. After the run, the idle largest free block is at least 20 KiB, enough for one measured login TLS peak. Idle free heap returns to within 1 KiB of the pre-run value.
5. Every application task keeps at least 1 KiB of unused stack.
6. Every refused heavy operation returns its documented retryable error and succeeds on retry after the load.
7. The full-capacity host serializer bounds pass in CI.

## Acceptance profiles

The criteria below are evaluated under two formally distinct profiles, by maintainer decision on 2026-12-05.

- **Realistic profile.** This is the S0 duration run:
  - full-capacity profile, MQTT connected where configured;
  - one event every 18 s, each with one HTTPS action, three parallel API reads including a full configuration read, an SSE viewer, and a save every 10 events;
  - 100 events, then 10 minutes idle.

  All criteria 1–7 apply.
- **Extreme-stress profile.** The same per-event work, plus:
  - an event every ~5 s for at least 30 minutes;
  - a SwitchBot login on each board;
  - a broker restart.

  Required: criteria 1, 2 (local path), 6 and 7, and every network action accounted for as a response, failure or drop. Criteria 3 and 4 are recorded as observations.

Criterion 2 is defined on the local path. Allocation failures elsewhere are recorded separately as residual issues and are not part of criterion 2.

## Closure and residual issues

**Results.** Evidence is in the [implementation status](history/IMPLEMENTATION_LOG.md#closed--resource-stabilization-adr-040).

- **Firmware.** The realistic ESP32 and C3-MQTT-off runs used commit `ab07682` (ELF `efdd3b617cd6` / `452e0e73951e`); their HTTPS target answered with an HTTP error after a complete TLS exchange. The other runs used `c257dd6c6616` / `22298d58dbe0`, which differ only by the UI retry window (`c5c1d16`) and use a working HTTPS endpoint.

| Profile | ESP32 (MQTT on) | C3, MQTT off | C3, MQTT on |
| --- | --- | --- | --- |
| Realistic | criteria 1–7 pass | criteria 1–7 pass | 1, 2, 5, 6, 7 pass; **3 fails** (3,200 B), **4 fails** (16 KiB) |
| Extreme stress (required items) | pass | not run | pass |
| Extreme stress (observations) | minimum heap 3,160 B; idle largest 29.7 KiB | — | minimum heap 164 B; idle largest 16 KiB |

**Residual issues** (open; Phase B must not worsen them and re-measures them):

| ID | Issue | Evidence | Disposition |
| --- | --- | --- | --- |
| R1 | C3 with MQTT enabled, realistic rate: minimum heap 3,200 B (< 8 KiB), idle largest block 16 KiB (< 20 KiB), 7 Wi-Fi allocation failures of at most 124 B. HTTPS 100/100, no local failure | `c3-mqtt-46min.json` | Open. Phase B is RAM-negative on the C3 (about −1.4 KB static, −2.6 KB Manual Test heap). Re-measured on the closure image (2026-12-06): minimum 2,512 B (criterion 3 still fails, in TLS windows), idle largest 31,744 B (criterion 4 now passes), no allocation failure ([evidence](evidence/phase-b/README.md#adr-040-realistic-profile-on-the-closure-image)). **Accepted by the maintainer (2026-12-07)** as a documented C3 limit. The access path and saves do not depend on a large contiguous block. The only exposed function is an HTTPS action after many cloud logins in one boot, and no such failure has been observed ([fragmentation test](evidence/phase-b/README.md)). A dedicated TLS arena for the cloud login and a scheduled restart were discussed and left out until a failure is observed. An 11-hour soak on v0.1.0-beta.2 without cloud logins (2026-12-08) showed no leak and no cumulative fragmentation: 1,189/1,189 HTTPS, the largest block recovering to 26,624 B ([soak](evidence/phase-b/README.md#c3-overnight-soak-2026-12-0708)). |
| R2 | Extreme stress: ESP32 minimum 3,160 B with 3 `httpd` allocation failures; C3 164 B with 45 `wifi` failures. Network actions: 1 dropped of 435 (ESP32), 3 failed of 470 (C3) | `*-assisted-acceptance-load.json` | Recorded observation; required items pass |
| R3 | MQTT over TLS cannot be verified on the bench: the broker uses a private CA, firmware trusts only the public bundle, and the MQTT TLS handshake is not serialized by the TLS gate | Session notes | Open; custom CA or verification opt-out is a future product decision |
| R4 | HTTP freshness is checked before a TLS-gate wait of up to 30 s, so the second HTTPS action of one event usually expires | Code review (both reports) | Fixed in B1 (`d706f04`): HTTPS pairs 20/20 instead of 10/20 on both boards ([evidence](evidence/phase-b-b1/README.md)) |
| R5 | The C3 receives no keypad events (stale association), so its `local-access` stack high-water is unmeasured | Session notes | **Closed 2026-12-07 (B6):** with the keypad associated with the C3 and MQTT up, real events left 4,736 B unused (5,116 B in the first series). No resize is needed. |
| R6 | The bench network blocks public hosts, so the HTTPS tests use the maintainer's ntfy health endpoint | Session notes | Environment limitation |

## Phase B entry conditions

**Amended on 2026-12-05.** Condition 2 is satisfied by the closure above, with the residual issues recorded. Phase B follows the [design](PHASE_B_DESIGN.md). Condition 3 is met by its RAM budget (net static delta ≤ 0 B per target). Condition 4 is executed as increment B6. The original wording follows.


Phase B (Access Schedules & Conditional Actions, including `${decision}` and `${reason}`) starts when:

1. S0, S1 and S2, plus any triggered reserve measures, are merged with evidence.
2. The acceptance scenario has passed on ESP32 and C3 on the same commit and is recorded in [implementation status](IMPLEMENTATION_STATUS.md).
3. The Phase B design states the following for each feature: static RAM as an ELF delta, peak per operation, and task or stack changes. Evaluation must use fixed-capacity tables in the local path, with no heap and no waiting on network or flash. Behavior without a valid clock must be defined, and this is a Phase B product decision.
4. After implementation, the scenario passes again with Phase B features populated.

The candidate for the roadmap's hardware acceptance is built from the commit that completes S2.
