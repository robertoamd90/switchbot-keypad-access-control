# Phase B candidate — evidence (2026-12-06)

**Scope:** B3–B5 of the [Phase B design](../../PHASE_B_DESIGN.md) implemented together, plus single-use credentials (maintainer request, 2026-12-06):
- access schedules on credentials;
- per-action conditions OK / KO / ALWAYS (the Lock button stayed OK only until the closure below);
- `${decision}` / `${reason}`;
- single use;
- the POSIX time zone setting.

The model as implemented is in design section 11. Physical keypad acceptance (B6) is still open.

**Baseline:** tag `phase-b-b2a`, ELFs `0a425c061df1` (ESP32) and `605f7d362408` (C3).

| Commit | Change |
| --- | --- |
| `6247665` | Core: conditions, credential schedules, single-use flag, SKAP v6 |
| `9a61789` | JSON API: schedule ops, credential schedule/single use/conditions, export/restore schema 5 |
| `34949e9` | Runtime: denial plans, decision variables, single-use consumption, time zone |
| `2b92def` | UI: schedules card, credential restrictions and conditions, time zone, history reasons |
| `592ef06` | Implementation record, ADR amendments, security notes, bench scenario |
| `80a827b` | Scenario: consumed token on the realistic-profile save |

**Candidate images** (development builds of `592ef06`): `a08fd2d7a223` (ESP32) and `778e5cafa068` (C3).

## Software verification

- **Host suite 79/79** (ASan/UBSan). New or extended tests cover:
  - the decision matrix: window edges, overnight windows, DST in both directions, no clock, conditions × decisions;
  - executor gating of denial plans;
  - validation, and the v6 golden digests;
  - JSON schema 5 round trip and refusals;
  - decision/reason expansion;
  - history codes 8/9;
  - time zone validation and persistence;
  - extracted single-use consumption: write-ahead marker, revision kept, consumed counter, fail-closed on lock and NVS errors;
  - stale credential editors refused after a consumption.
- **Browser lifecycle (Chrome, real embedded UI):**
  - schedule create and display;
  - credential schedule, single use and per-action condition saved;
  - Lock without restrictions;
  - a stale editor refused after a consumption, with live reload showing "Disabled · single use";
  - time zone saved and reloaded;
  - compact profile v6 accepted, v7 and mismatched labels refused.
- **Local CI core PASS at `592ef06`:** host, packaging, UI lifecycle, ESP32/C3 candidates and the private installer. No GitHub Actions minutes were used.

## Static ([static-sizes.json](static-sizes.json))

| | ESP32 | C3 |
| --- | ---: | ---: |
| DRAM (.data + .bss) | **+328 B** | **+344 B** |
| of which schedule table + single-use state (`app`) | +208 B | +208 B |
| of which libc time-zone state (`tzinfo`, names) | ≈ +120 B | ≈ +130 B |
| Flash code + data | +10,140 B | +10,490 B |
| Application image / OTA slot (1,900,544 B) | 1,378,336 B (72.5 %) | 1,465,328 B (77.1 %) |

- Cumulative against the ADR-040 closure (`af36917`): −1,496 B on the ESP32 and −968 B on the C3. The ≤ 0 B budget is met on both targets.
- `sizeof(access_settings_t)`: 25,752 B (ESP32) and 17,048 B (C3), +200 B each.
- Maximum SKAP v6: 23,145 B with four full schedules, against a budget of 24,576 B.
- No stack size was changed.
- In the linked image, picolibc's `localtime_r` re-parses `TZ` on each call (`getenv`, `sscanf`, `strtoul`, `__tzcalc_limits`) and calls no allocator.

## Bench

**Profile preservation:**
- Application-only OTA B2a → Phase B on both boards, read from `ota_1` first.
- The v5 profiles decoded unchanged: `scripts/s0-scenario.py verify` passed for configuration, MQTT settings and HTTP-detail digests, and the keypad association and revision were kept.
- Every later save wrote v6. The full v6 profile (capacity credentials and four full schedules) reloaded after at least 8 reboots on each board.
- Both boards were restored and verified after every series.

### Save paths under load ([saves-probe.json](saves-probe.json))

**Method:** `s0-scenario.py saves 20` with a 1 Hz timeline, 4 runs per board, each after a fresh boot. The image was `2b92def`, code-identical to `592ef06`.

**Results:**
- **160/160 saves accepted**, revision advanced, no `storage_error`, no allocation failure.
- Path inferred from the pre-attempt sample:
  - one ESP32 run and one C3 run took the snapshot path (largest block below `sizeof(access_settings_t)`). This is the first time the bench reached it with a full profile, and every save succeeded;
  - the firmware does not report the path, so the inference is approximate.
- Minimum heap since boot:
  - ESP32: 15,216 / 5,756 / 14,424 / 16,144 B. The 5,756 B run is the snapshot run; its fall happened during saves.
  - C3: 20,184 / 19,008 / 19,356 / 18,960 B.
  - This probe saves right after every TLS start and is a stress observation. Criterion 3 applies to the realistic profile below.
- **Free heap after each save falls by about 100–135 B per save, and identically with B1 and B2a** (`saves3` timelines: 123–135 B per save on both images). This is pre-existing, not Phase B.

### Realistic profile ([realistic-profile.json](realistic-profile.json))

**Method:** `scripts/ab-heap.py`, 4 runs per board on `592ef06`. Same profile and workload as B1/B2a:
- 10 events 18 s apart, each with one HTTPS Manual Test and three parallel API reads, with one save;
- the C3 adds a synthetic pulse and MQTT every 5 events;
- 90 s boot and 30 s idle.

Full-capacity profile with four full schedules; time zone set to the CET rule during the runs.

**Deviation:** the HTTPS target answers 404 after a complete TLS exchange. SKAC counts that as failed. B2a's target answered 200. The TLS work is the same; ntfy is no longer used.

| | ESP32 B2a (4 runs) | ESP32 Phase B | C3 B2a (4 runs) | C3 Phase B |
| --- | --- | --- | --- | --- |
| Minimum free heap since boot | 10,528 / 6,912 / 12,168 / 11,908 | 14,760 / 14,100 / 10,172 / 8,352 | 880 / 4,204 / 2,340 / 12,744 | 7,848 / 9,196 / 6,872 / 11,568 |
| Lowest sampled largest block | 12,800 – 18,432 | 14,336 – 21,504 | 7,680 – 9,216 | 7,936 – 10,752 |
| Idle free heap after boot | median 48,388 | 47,900 – 47,920 | median 49,358 | 48,520 – 48,960 |
| Idle largest block | 47,104 | 45,056 – 47,104 | 38,912 – 40,960 | 38,912 |
| HTTPS exchanges / dropped | 40 / 0 | 40 / 0 | 40 / 0 | 40 / 0 |
| Saves (refused by TLS gate → accepted on retry) | 4 → 4 | 4 → 4 | 4 → 4 | 4 → 4 |
| Allocation failures (local path) | 0 (0) | 0 (0) | 0 (0) | 0 (0) |

- **No regression.** The minima are within or above the B2a distribution on both boards. Idle free heap is about 0.5 KB lower, consistent with the static cost.
- **8 KiB indicator (A/B, not the ADR-040 criterion 3; corrected 2026-12-06).** These are 10-event A/B runs, shorter than the ADR-040 realistic profile (100 events and 10 minutes idle), so they compare images; they do not evaluate criterion 3. Criterion 4 (idle largest block and idle recovery after the run) was not evaluated. Runs at or above 8 KiB:
  - ESP32 4/4;
  - C3 2/4 (B2a: 1/4), consistent with residual R1, not worsened.
- Every MQTT test was submitted (C3, 8/8).

**Stack** (minimum unused over all runs and save series, 1 KiB required):

| Task | ESP32 | C3 |
| --- | ---: | ---: |
| `local-access` (no keypad events) | 5,016 | 5,112 |
| `access-history` | 1,564 | 1,836 |
| `httpd` (including the time zone save, which calls `tzset`) | 2,808 | 3,116 |
| `http-actions` | 1,780 | 2,516 |
| `mqtt-output` | 2,240 | 2,308 |

**Time zone:**
- Saved through the API on both boards.
- An invalid rule was refused.
- The value persisted across five reboots.
- It was restored to `UTC0` at the end. It is now stored explicitly instead of being the default, with the same effect.

## Not verified (needs the maintainer, B6)

- Keypad presses:
  - allowed;
  - disabled;
  - outside schedule;
  - single use: first press allowed, second denied, reboot keeps it disabled, manual re-enable works.
- KO/ALWAYS actions running on real denials.
- `${decision}` and `${reason}` in real payloads.
- History reason labels from real events.
- `local-access` stack and heap counters around a real scheduled event. On the ESP32 the B1 measurement left 4,968 B unused; the TZ parse adds an `sscanf` frame.
- C3 `local-access` with keypad events (R5).
- Long-duration and extreme-stress profiles of the complete Phase B.

## Closure: Lock credential, clock card and one format

**Changes:** design [section 12](../../PHASE_B_DESIGN.md#12-closure-lock-credential-clock-card-and-one-format-2026-12-06).

| Commit | Change |
| --- | --- |
| `67a5646` | Clock card: geographic zones resolved in the browser, board time and sync status |
| `d6a2651` | Lock button as a credential; SKAP v7 / JSON schema 6 only; legacy readers removed |
| `81d0c0c` | Host tests for the Lock model and single-version formats |
| `6a9e8f4` | UI and bench tooling: current formats only, Lock restrictions in the editor |

**Images** (development builds of `6a9e8f4`, archived in `build/b1/phase-b-lock`): `bc88186a53ae` (ESP32) and `c20d9e9668da` (C3).

**Software verification:**
- **Host 79/79** (ASan/UBSan). Covered:
  - Lock press allowed, disabled (KO only), missing (`no_rule`) and malformed;
  - Lock schedule, single use and conditions through the edit API;
  - Lock not deletable, recreated at reassociation and restore;
  - personal capacity unaffected by Lock slots;
  - SKAP v1–v6, JSON schemas ≠ 6, template schemas < 4, history v1/v2/v4, config schema 1 and backup schema 1 refused;
  - v7 golden digests;
  - admission reserve 21,537 / 14,817 B, as computed from the format.
- **Browser lifecycle PASS:**
  - Lock editor shows restrictions and conditions, with no Delete;
  - files from older firmware are refused with a clear message;
  - the zone picker is checked against host zoneinfo.
- **Local CI core PASS at `6a9e8f4`.** No GitHub Actions minutes were used.

**Static** (`build/b1/phase-b-tz` → `build/b1/phase-b-lock`):

| | ESP32 | C3 |
| --- | ---: | ---: |
| DRAM (.data + .bss) | −1,952 B | −928 B |
| Flash code + data | −4,920 B | −5,570 B |
| Image / OTA slot | 1,380,256 B (72.6 %) | 1,467,088 B (77.2 %) |

- **DRAM.** Each policy copy drops 16 B × 132 rules (ESP32) or 16 B × 68 rules (C3); the four devices drop their 48 B Lock name. Both figures match the measurement exactly.
- **Against `af36917`.** The cumulative static delta is −3,440 B (ESP32) and −1,896 B (C3), including the clock card (+8 / 0 B).

**Bench transition (first attempt blocked by a confirmation deadlock, fixed, then completed).**
- **Read-only checks on both boards:**
  - SKAP v6, revisions 3303 and 3172, no `storage_error`, both on `ota_1` (2162688);
  - history: 32 retained v3 records each, all from 2026-12-06, no `storage_error`;
  - the host-converted schema 6 profiles restore cleanly with the new code, offline.
- **Maintainer decision (option A).** A Bearer token cannot be read back. Those actions (ESP32 action 4, C3 action 8) are restored disabled, with authentication None, and the token is re-entered during acceptance.
- **Attempt, 2026-12-06.** Application-only OTA to `6a9e8f4` on the C3 (`c20d9e9668da`) and `39210b9`-pre on the ESP32 (`3f973fca251e`), both into `ota_0`. Both booted with `storage_error` as designed, keypad association kept. The restore was refused ("Firmware update startup check is in progress"):
  - edits wait while the image is unconfirmed;
  - the image is confirmed only when healthy, which needs a readable profile;
  - so a format-change image could never be restored or confirmed. Any further OTA is also refused until confirmation.

  Nothing was written: the v6 profiles, HTTP details and history are intact in NVS.
- **Fix (`39210b9`, ADR-042 amendment).**
  - Edits during the startup check are allowed only while the stored profile is unreadable.
  - The boot check keeps polling and confirms the image once healthy.
  - Static: DRAM/IRAM unchanged; flash code +52 B (ESP32), +98 B (C3).
  - Images `b633ccb06914` (ESP32) and `2212b4cf7636` (C3), archived in `build/b1/phase-b-confirm`; local CI core PASS.
- **Completed after the maintainer's power cycles (2026-12-06).**
  - **Rollback.** Both boards rolled back by themselves to `592ef06` on `ota_1`. Profiles (revisions 3303 and 3172), history and associations were intact.
  - **Transition with `39210b9`.** Application-only OTA into `ota_0`, then restore of the converted profile and the HTTP details. Bearer actions were restored disabled, with authentication None.
  - **Confirmation.** The image was confirmed right after the restore (`ota_state` VALID).
  - **Reboot check** (`ota-update.py --same`), identical before and after:
    - profile;
    - HTTP-detail digests;
    - history (32 records each);
    - keypad association (generations 10 and 11);
    - Wi-Fi, AP, MQTT and authentication settings.

    The only new member is the clock card's empty `timezone_name`, which `592ef06` does not report.
  - **ESP32 credentials.** The restore disabled the four credentials with GPIO actions (Lock, NFC 1, Fingerprint 11/12). This is the existing wiring revalidation: after `storage_error` the previous hardware is empty, so every restored output counts as new. The wiring is unchanged, so they were re-enabled with their original values.
  - **Profile.** Both profiles equal the converted documents, and each board has one Lock per keypad.
  - **Tokens.** The maintainer re-entered the Bearer tokens (ESP32 action 4, C3 action 8). Both actions are enabled with a token, which survived the measurement reboots.
  - **Images on the boards:** `b633ccb06914` (ESP32) and `2212b4cf7636` (C3), now on `ota_1` after the measurement reboots.

### Realistic profile on the final image ([realistic-profile-v7.json](realistic-profile-v7.json))

**Method.** Same as the Phase B candidate:
- `scripts/ab-heap.py`, 4 runs per board;
- full capacity: 128/64 personal credentials plus the Lock, 32 actions, four full schedules, SKAP v7;
- CET-1CEST during the runs;
- the two boards ran in parallel.

| | ESP32 Phase B (`592ef06`) | ESP32 final (`39210b9`) | C3 Phase B | C3 final |
| --- | --- | --- | --- | --- |
| Minimum free heap since boot | 14,760 / 14,100 / 10,172 / 8,352 | 13,944 / 15,960 / 12,468 / 13,072 | 7,848 / 9,196 / 6,872 / 11,568 | 10,700 / 9,068 / 3,968 / 8,640 |
| Lowest sampled largest block | 14,336 – 21,504 | 13,824 – 23,552 | 7,936 – 10,752 | 7,680 – 10,752 |
| Idle free heap after boot | 47,900 – 47,920 | 49,780 – 49,836 | 48,520 – 48,960 | 49,644 – 49,852 |
| Idle largest block | 45,056 – 47,104 | 47,104 | 38,912 | 38,912 – 40,960 |
| HTTPS exchanges / dropped | 40 / 0 | 41 / 0 | 40 / 0 | 40 / 0 |
| Allocation failures | 0 | 0 | 0 | 0 |

- **Idle heap.** It rose by about 1.9 KB (ESP32) and 1.0 KB (C3), matching the static saving (−1,952 / −928 B).
- **8 KiB indicator (A/B, not the ADR-040 criterion 3; corrected 2026-12-06).** Same 10-event A/B method as above, so not a criterion 3 evaluation; criterion 4 was not evaluated. The ADR-040 realistic profile on the closure image is [below](#adr-040-realistic-profile-on-the-closure-image).
  - ESP32: 4/4 runs.
  - C3: 3/4 runs (Phase B 2/4, B2a 1/4).
  - The C3's 3,968 B run is below the Phase B lowest (6,872 B) but within the B2a distribution (880–12,744 B). This is residual R1, not a new failure mode: no allocation failed and every action ran.
- **Saves.** Every save was accepted, after the usual single TLS-gate refusal.
- **Real keypad event.** ESP32 run 4 includes a real NFC 1 press (allowed). During the workload, `prepare` maps real credentials to the synthetic actions, so it ran a 500 ms pulse on the first output, the test MQTT publish and the synthetic HTTPS request.

**Stack** (minimum unused over all runs, 1 KiB required):

| Task | ESP32 | C3 |
| --- | ---: | ---: |
| `local-access` (ESP32: includes one real keypad event) | 4,972 | 5,108 |
| `access-history` | 1,556 | 1,976 |
| `httpd` | 2,800 | 3,068 |
| `http-actions` | 1,800 | 2,596 |
| `mqtt-output` | 2,036 | 2,320 |

**Restoration.**
- **Schedule overwrite.** `s0-scenario.py populate` overwrote the ESP32's own schedule "Fascia 1" (slot 1) with a synthetic one. It was restored from the converted document. `populate` now fills only free slots.
- **Snapshots.** The acceptance snapshots were regenerated from the verified state. `KEEP` no longer normalizes pre-Phase B snapshots.
- **Final check.** Both boards equal their original profiles, MQTT settings and HTTP details; the C3 time zone is back to `UTC0`.
- **History.** The measurement Manual Tests rotated the 32-record history window. A local copy of the earlier records is kept outside the repository.

### ADR-040 realistic profile on the closure image

Evidence: [realistic-profile-v8.json](realistic-profile-v8.json).

**Image and bench state.**
- Firmware `c4c3bc8` on both boards: ESP32 ELF `cc9c736e6e8b`, C3 ELF `23273fce83f5`. `82ab5d0` changes only the JSON restore.
- Both boards were moved to SKAP v8 / schema 7 with the same procedure as the v7 transition:
  - profile equal to the converted document;
  - history 32/32;
  - association, Wi-Fi, MQTT and authentication unchanged;
  - checked across a reboot.
- On the ESP32, the four credentials with GPIO actions were re-enabled after the wiring revalidation. The Bearer actions (ESP32 action 4, C3 action 8) are disabled without a token until the maintainer re-enters it.

**Method.** The ADR-040 protocol, not A/B:
- full-capacity profile;
- a settings-preserving reboot, then 90 s of boot wait;
- 100 events 18 s apart, then 600 s idle;
- each event: one HTTPS Manual Test to a 2xx health endpoint (R6), three parallel API reads, an SSE viewer, and a save every 10 events;
- MQTT enabled on both boards;
- both boards ran in parallel;
- the keypads were suspended during the runs, so a real press would be recorded and run nothing.

| | ESP32 | C3 |
| --- | ---: | ---: |
| Criterion 1: boot ID unchanged | yes | yes |
| Criterion 2: HTTPS responses / failed / dropped; allocation failures (local path) | 100 / 0 / 0; 0 (0) | 100 / 0 / 0; 0 (0) |
| Criterion 3: minimum free heap since boot (≥ 8,192 B) | **13,048 — pass** | **2,512 — fails (R1)** |
| Lowest sampled largest block during the load | 26,624 | 25,600 |
| Largest block / free heap at the end of the load | 26,624 / 48,124 | 31,744 / 48,404 |
| Criterion 4: idle largest block after 10 min (≥ 20,480 B) | 26,624 — pass | 31,744 — pass |
| Criterion 4: idle free heap, before → after | 42,078 → 49,216 — pass | 41,965 → 49,492 — pass |
| Criterion 6: saves refused by the TLS gate → accepted on the first retry | 10 → 10 | 10 → 10 |

- **C3 minimum.** The minimum fell at events 2 and 54, both during an HTTPS exchange with parallel reads, and not at a save. This is R1, as in every earlier C3 run with MQTT on. The run had no allocation failure; the earlier R1 run had 7 Wi-Fi failures. Criterion 4, which failed in R1 at 16 KiB, passes here.
- **Pre-run idle.** The value is sampled right after the boot wait, before MQTT and TLS settle, so it is lower than the post-run idle.
- **Criterion 5 (stack, at least 1 KiB unused).**
  - Every application task passes. Lowest: ESP32 `access-history` 1,636 and `http-actions` 1,784; C3 `access-history` 1,828.
  - `local-access` had no keypad event, so its value covers Manual Tests only: 5,020 (ESP32), 5,112 (C3).
  - SDK tasks below 1 KiB, ESP32 only: `ipc0` 372, `ipc1` 500, `IDLE0` 972, `IDLE1` 964. They are not application tasks, and their stacks were not changed. The C3 `IDLE` task has 1,180.
- **Criterion 7.** The host serializer bounds pass, with view capture at 2,248 B.

**Scoped save measurement** (20 saves, no HTTPS session, 1 Hz sampling, after a settings-preserving reboot):

| | ESP32 | C3 |
| --- | ---: | ---: |
| Saves accepted (dense candidate path) | 20/20 (20) | 20/20 (20) |
| Candidate size (`sizeof(access_settings_t)`) | 23,800 | 16,120 |
| Largest drop below the pre-save free heap (upper bound from new minima) | 28,412 | 18,712 |
| Minimum free heap after the series | 21,604 | 31,180 |
| Allocation failures | 0 | 0 |

A save takes the candidate plus a persistence chunk and parse buffers, all released afterwards: the lowest sampled free heap was 49,920 B (ESP32) and 49,424 B (C3).

**History.** History keeps 32 records. The 120 Manual Test records of these runs replaced the 32 records that were present after the transition, and those had not been exported. The records from before the v7 measurement are kept in `build/acceptance/history-before-measure-*.json` (not committed).

**Not measured here.**
- The extreme-stress profile, which needs a SwitchBot login and a broker restart.
- The C3 `local-access` stack with real keypad events (R5).
- Pulse timing while MQTT holds the mutex.

## Physical acceptance B6 (2026-12-07)

Evidence: [physical-acceptance-2026-12-07.log](physical-acceptance-2026-12-07.log), written by a read-only history watcher. It lists every keypad event with its decision and per-action outcome.

**Setup.**
- Candidate `0cdae8c` on both boards, `ota_0`, image confirmed. ESP32 ELF `0639c2c96d08`.
- The keypad is associated with and operated by the ESP32. The C3 keeps an old association with the same keypad address, which the maintainer declared not relevant, so the C3 received no keypad event.
- Real actions: Relay 1/2 pulses, MQTT, and an HTTPS notification (ntfy, Bearer token re-entered by the maintainer).
- Presses by the maintainer.

| Item | Events | Result |
| --- | --- | --- |
| Allowed (Lock, Fingerprint 12) | #2455–#2457 | ALLOW; relays, MQTT and HTTP 200 |
| Disabled credential with an ALWAYS notification | #2458 | `disabled`; only the notification ran; payload `denied` / `disabled` |
| Outside schedule (08:00–12:15 at 14:13) | #2459 | `outside_schedule`; only the notification ran |
| Single use: first use, second use | #2460, #2461 | ALLOW then `disabled` |
| Stale editor save after the consumption | — | refused ("Configuration changed") |
| Single use across a reboot; manual re-enable | #2462, #2463 | still `disabled`; ALLOW after the re-enable |
| Suspended keypad (Lock, credential with ALWAYS) | #2464, #2465 | `keypad_suspended`; nothing ran |
| Suspension across a reboot | #2466 | `keypad_suspended` |
| Resume: single use not consumed while suspended | #2467 | ALLOW |
| Lock with no actions | #2468 | `no_rule`; nothing ran |
| Lock with only a KO action | #2469 | ALLOW; nothing ran |

**Extreme stress (ESP32).**
- During a SwitchBot account login: #2470–#2472 ALLOW, with the relay pulse and HTTP 200.
- During a broker restart: #2473 ALLOW, relays run, MQTT `dropped`. After the restart: #2474 ALLOW, MQTT queued. MQTT reconnected on its own.
- After these runs:
  - no reset (boot ID unchanged);
  - `fault` false;
  - 0 allocation failures, local path included;
  - HTTP 6/6 with a 200 response;
  - MQTT 5 submitted, 1 dropped while the broker was down.
- **Minimum free heap since boot: 6,776 B (R2 observation).** The largest block afterwards was 40,960 B.
- **Stack unused minimum.**
  - Application tasks: `local-access` 4,296 B (real keypad events). The lowest is `access-history` at 1,720 B.
  - SDK tasks: unchanged at `ipc0` 372, `ipc1` 484, `IDLE0` 972 and `IDLE1` 964.

**Time zone.**
- The stored zone was `CET-1CEST`: daylight time with no rule. POSIX leaves the transition dates to the C library.
- The maintainer re-selected Europe/Rome, which stores `<+01>-1<+02>,M3.5.0/2,M10.5.0/3`.
- Schedule decisions used the correct local time.

**Findings** (all three fixed after the session, see below).
1. The firmware accepts a daylight-time name without transition rules (`CET-1CEST`). Its transition dates are then implementation-defined, not the zone's own.
2. The keypad list shows the "Suspended" badge late. The list refreshes only the BLE status, not the access configuration.
3. A save refused for a stale editor shows "Configuration changed. Refresh and try again.", which does not make clear that nothing was saved.

**Not verified.**
- The C3 real keypad path (R5): the keypad is not associated with the C3.
- An enrolled but unmapped credential (`unknown_credential`): no such credential was presented.
- The `localtime_r` allocation counter around a scheduled event. Schedule decisions were correct and recorded no allocation failure, but the scoped counter was not read.

**Fixes after the session.**
1. A daylight-time zone needs its transition rule; `CET-1CEST` alone is refused. The C3 stores `UTC0`. The ESP32 stores the derived Europe/Rome rule. Neither board is affected.
2. Suspend and Resume redraw the keypad list at once. The list also polls the access status every 4 s, like the keypad page, so a change made from another browser shows within one poll. A refresh asked for while another is still running starts when that one ends; before, it was skipped until the next poll. The first fix (`96d0757`) only polled every 10 s, and the maintainer found it too slow.
3. Every failure written by an operation uses one error style: red background, bold. The style stays until the element shows other text. Stale-revision refusals of a save start with "Not saved:".

**Candidate `96d0757`.**
- Local CI core: PASS. Flash: +256 B on each target (ESP32 1,382,688 B, C3 1,469,648 B). Static RAM: unchanged.
- Installed on both boards by an application-only OTA. Both now run from `ota_1` (2162688), image confirmed. ESP32 ELF `b68338c588dd`, C3 ELF `6b14df00e182`.
- Unchanged by the update:
  - access configuration;
  - HTTP details (compared by digest), with the Bearer tokens still configured;
  - association;
  - Wi-Fi, time zone and MQTT;
  - history.
- On the C3, `CET-1CEST` is refused with HTTP 400 and the stored zone is unchanged.

**Candidate `ad4e08b`** (immediate list redraw on Suspend/Resume).
- Local CI core: PASS. Flash: +16 B on the ESP32 (1,382,704 B) and +32 B on the C3 (1,469,680 B).
- Installed by an application-only OTA on both boards. Both now run from `ota_0` with the image confirmed: ESP32 ELF `b468e370a222`, C3 ELF `4232805bab8e`.
- The state comparison is identical, Bearer tokens included.

**Suspended badge, second correction** (the maintainer found `ad4e08b` still slow and erratic).
- **Cause.** The keypad cards come from `/api/keypad`, but the suspension came from the access configuration. That is a separate and much heavier request, which can be deferred or refused while the controller is busy. So the badge depended on which of the two requests arrived last.
- **Fix.** `/api/keypad` reports `suspended` for each keypad, so the card and its state always arrive together. The access configuration is no longer involved, and the extra list polling added in `ad4e08b` is removed.
- **Display.** A suspended keypad shows one amber "Suspended" state badge in place of "Ready"/"Connected", on the list and on the keypad page. Before, a red badge was placed next to "Ready".
- **Schedule editor.** The Name field had no `type`, so it missed the standard field style. The time fields had no style either. Both now use the standard style.

**Candidate `fbc109a`.**
- Local CI core: PASS. Flash relative to `ad4e08b`: ESP32 +144 B (1,382,848 B), C3 +144 B (1,469,824 B).
- Installed by an application-only OTA. Both boards now run from `ota_1` with the image confirmed: ESP32 ELF `176c9b8ddae9`, C3 ELF `ef5a59c1b742`.
- The state comparison is identical. `/api/keypad` reports the suspension that the maintainer had set on the ESP32 keypad.

**Candidate `dc07556`.**
- The four name fields now opt out of password-manager autofill. The schedule form, with one text field and a submit button, was being offered stored logins.
- Local CI core: PASS.
- Installed by an application-only OTA. Both boards now run from `ota_0` with the image confirmed: ESP32 ELF `a4d46af7ca44`, C3 ELF `db031667052e`.
- The state comparison is identical.

## C3 real keypad session (2026-12-07)

**Setup.**
- The keypad was associated with the C3 (`dc07556`). The maintainer then enabled MQTT and associated it again, with MQTT up during the login and the association. The C3 is now at generation 14.
- The ESP32 credential mappings are saved in `build/acceptance/runs/physical-2026-12-07/esp32-before-c3-session.json` (not committed). They are restored after the keypad goes back to the ESP32.

**Events** ([events log](physical-acceptance-2026-12-07.log) is the ESP32 session; this session is in [physical-acceptance-c3-2026-12-07.log](physical-acceptance-c3-2026-12-07.log)).
- Lock: `no_rule`, nothing ran.
- Fingerprint 12, Fingerprint 10 and NFC 1 (enrolled on the keypad, not mapped on the C3): `unknown_credential`, nothing ran.
- Every event was verified natively; the keypad reported 0 rejected events.

**Resources (C3 with MQTT up).** Measured after a cloud login, an association, the maintainer's MQTT and HTTPS Manual Tests and the events above:
- minimum free heap since boot: 14,332 B;
- largest free block: 24,576 B;
- 0 allocation failures.
- **R5:** `local-access` keeps 5,116 B of stack unused with real keypad events. The lowest application task is `access-history` with 1,980 B.

**Finding: the first click on "Associate this keypad" often fails.**
- The device list fills while the post-login BLE search still runs, which enables the button.
- The firmware refuses an association while a search runs, so the first click returns an error and the second one works.
- The maintainer could not read the message, so the cause was inferred from the code.
- Fix: the button stays disabled and reads "Searching…" until the search ends. "Search again" already behaved this way.

**Candidate `9cfdb98`.**
- Local CI core: PASS.
- Installed by an application-only OTA on both boards. The state comparison is identical, Bearer tokens included.
- On the C3, `ota-update.py` reported "settings summary changed": the access revision went from the pre-OTA value to 226.
  - This is the documented pairing reconcile (see [FIRMWARE_STABILITY.md](../FIRMWARE_STABILITY.md)). An association rebinds the keypad in memory and is not saved by itself. At boot, the stored profile is reconciled again with the stored pairing, so the revision restarts from the saved one plus the rebind.
  - The configuration is unchanged.
  - A settings-preserving reboot (`--same`) then kept revision 226 and every other summary field.

**C3 session, continued.**
- The association was repeated on `9cfdb98` (generation 15). The maintainer confirmed that the Associate button stays disabled until association is possible and then works on the first click.
- Lock gave `no_rule`. Fingerprint 12, Fingerprint 11, NFC 1 and **PIN 11** gave `unknown_credential`. Nothing ran.
- **Finding:** with no saved zone (`UTC0`), the clock card pre-selects the browser zone. The maintainer read this as already configured. The hint ("Detected from this browser. Save to apply it") was plain text.
- **Fix** (as asked by the maintainer): an unset board shows UTC selected, which is what it uses. The browser zone is the first entry of the list, marked "(this browser)", followed by the full list. Nothing is pre-selected that is not saved.

**Zone list order** (maintainer request): UTC, then the browser zone, then every zone with its current UTC offset; "Custom rule" last.

**ESP32 outage 16:38–17:16.** The ESP32 was unreachable, and then reported a fresh boot. The maintainer confirmed that its power had been removed by mistake. It is not a firmware event. Configuration, association and MQTT came back on their own.

**C3 session, mapped credentials (`f108e44`, MQTT up, Europe/Rome saved).**
- Fingerprint 12 (#3304): ALLOW. Relay 1 pin, MQTT queued, HTTP 200.
- NFC 1 (#3305), outside the Mon–Fri 08:00–13:00 schedule: `outside_schedule`. Only the ALWAYS HTTP action ran.
- The Lock with the same schedule (#3301): `outside_schedule`, HTTP only.
- Counters: HTTP 4/4 with a 200 response; MQTT 1 submitted, 0 dropped; 0 allocation failures.
- C3 resources on this boot (logins, associations, Manual Tests and events, MQTT up):

| Measure | Value | Criterion | Result |
| --- | ---: | --- | --- |
| Minimum free heap since boot | 12,396 B | criterion 3: ≥ 8,192 B | pass |
| Largest free block after 11 min idle | 14,336 B | criterion 4: ≥ 20,480 B | **fails (R1)** |
| Free heap after 11 min idle | 49,700 B | — | — |
| `local-access` unused stack | 4,736 B | ≥ 1 KiB | pass (R5 closed) |

The heap is recovered, but it stays fragmented after the cloud TLS session. This is the R1 criterion-4 failure already recorded for the C3 with MQTT on, so it is not a regression.

**Keypad back to the ESP32.**
- The keypad was associated with the ESP32 again (generation 11). The maintainer confirmed that the Associate button waited for the search.
- The four ESP32 mappings were recreated through the admin API from the saved copy, and they compare equal field by field.
- Fingerprint 12 (#2479): ALLOW. Relay 1, MQTT queued, HTTP 200.

**C3 cloud-login fragmentation test** (`f108e44`, MQTT up, settings-preserving reboot first, no association).

| Step | Free heap | Largest free block | Minimum since boot |
| --- | ---: | ---: | ---: |
| Idle after boot | 42,308 | 32,768 | 38,488 |
| After login 1 (wizard closed) | 49,336 | 31,744 | 16,576 |
| After login 2 (same boot) | 48,724 | 23,552 | 16,576 |
| After an HTTPS Manual Test (200) | 41,388 | 25,600 | 16,576 |

- 0 allocation failures throughout.
- One login barely fragments the heap. A second login in the same boot lowers the largest block to about 23 KiB.
- HTTPS still works afterwards.
- The 14,336 B largest block seen earlier came after several logins and associations in one boot.

**Assessment.**
- The access path and saves do not depend on a large contiguous block. Saves fall back to small allocations.
- HTTPS actions need a block as large as the server's largest TLS record (at most about 16 KiB). They kept working in every case.
- The residual risk is an HTTPS action failing after many cloud logins in one boot. It has not been observed.
- The MQTT-off comparison was skipped. It would only identify the source, which matters only if the fragmentation is to be fixed.

## C3 overnight soak (2026-12-07/08)

**Setup.** C3 SuperMini on v0.1.0-beta.2 (ELF `bf3d3e1cae02`, `ota_1`), MQTT up, Europe/Rome saved. The soak started from the boot after the application-only OTA, with no SwitchBot cloud login in that boot. Driver: `scripts/soak.py 192.168.10.106 11` ([samples](soak-c3-2026-12-07.jsonl), one per minute).

**Load for 11 hours (22:33–09:33).**
- One marked synthetic HTTPS GET action to the ntfy health endpoint (R6), run as a Manual Test every 30 s.
- Browser-like reads of status and live state every 5 s, plus access, keypad and history pages every 20 reads.
- A save renaming the synthetic action every 30 minutes.

**Results.**

| Measure | Value |
| --- | --- |
| HTTPS Manual Tests | 1,189 submitted, 1,189 responses, 0 failed, 0 dropped |
| API reads / saves | 19,607 reads, 0 errors; 19 saves, 0 errors |
| Reboots / allocation failures / MQTT down samples | 0 / 0 / 0 |
| Free heap | 48,340–49,824 B over the whole run; 48,812 B at the end |
| Largest free block | oscillates between 18,432 and 26,624 B and returns to 26,624 B repeatedly (last at 657 min); 26,624 B at the end, equal to the start |
| Minimum free heap since boot | 20,340 B in the first hour, 15,308 B after 1 h, 15,196 B at the end (−112 B in 9 h) |

**After the soak.** The driver removed the synthetic action (`remaining: []`). The configuration snapshot (actions, credentials, schedules, outputs, board, Wi-Fi, MQTT, HTTP action details and Bearer token presence) is identical to the one taken before the soak; only the history sequence advanced, by exactly the 1,189 Manual Tests.

**Assessment.**
- No leak and no cumulative fragmentation under ordinary long-running use: free heap is flat and the largest block recovers fully.
- The largest block dips below the 20,480 B idle criterion during load and recovers. HTTPS kept working at every dip.
- This boot had no cloud login, so the soak does not exercise the R1 trigger (several SwitchBot logins in one boot); R1 stays an accepted limit as recorded.
