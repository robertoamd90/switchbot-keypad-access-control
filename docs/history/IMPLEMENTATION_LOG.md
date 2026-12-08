# Implementation log (historical)

> Chronological checkpoint record up to v0.1.0-beta.1, kept as evidence. Paths, branches and "current" labels refer to their own checkpoint. The current state is in [implementation status](../IMPLEMENTATION_STATUS.md).

## Current work — Phase B (ADR-041)

**Design:** [PHASE_B_DESIGN.md](../PHASE_B_DESIGN.md). **Branch:** `feat/touch-beta`. Update this section at every checkpoint.

- **Stage:** increment **B1 accepted by the maintainer on 2026-12-05** on the measured evidence; checkpoint tag `phase-b-b1` ([evidence](../evidence/phase-b-b1/README.md)). **B2a (48 B rule record) accepted by the maintainer on 2026-12-05**; checkpoint tag `phase-b-b2a` ([evidence](../evidence/phase-b-b2a/README.md)): SKAP bytes unchanged, −1,056 B (ESP32) / −544 B (C3) static as predicted, no realistic-profile regression, 440/440 saves under load. The lower C3 minimum of the first save series did not reproduce in the targeted 1 Hz check (p = 0.89). Every fall of the minimum was in a TLS window with both images (B1 down to 8.9 KB), never after a save. It is recorded under R1. **B2b dropped on 2026-12-06 by [ADR-042](../DECISIONS.md#adr-042--no-backward-compatibility-before-the-first-public-release)** (no backward compatibility before the first public release): schedule and condition fields land with B3 (SKAP v6) and B4 (SKAP v7), one format at a time. The [preparation](PHASE_B_B2B_PREPARATION.md) is kept as superseded history; its measurements stay valid.
- **Phase B candidate (2026-12-06, under the maintainer's Phase B mandate):** B3–B5 and single-use credentials implemented together at `592ef06` ([evidence](../evidence/phase-b/README.md), [implementation record](../PHASE_B_DESIGN.md#11-implementation-record-2026-12-06)). It includes:
  - access schedules on credentials with a POSIX time zone;
  - OK/KO/ALWAYS per assigned action (Lock OK only);
  - `${decision}`/`${reason}`;
  - single use (write-ahead NVS marker, fail-closed);
  - SKAP v6 and JSON schema 5.

  Verified so far:
  - host 79/79, the browser lifecycle and local CI core PASS;
  - static +328 B (ESP32) / +344 B (C3) against B2a, −1,496 / −968 B cumulative against `af36917`;
  - bench: profiles preserved across OTA, 160/160 saves under load (snapshot path reached and passed for the first time), and the realistic profile without regression (minima within or above B2a, zero allocation failures).

  **Open:** physical acceptance B6 (keypad presses, real denial actions, `localtime_r` stack on a scheduled event, C3 R5).
- **Phase B closure (2026-12-06, maintainer requests before final acceptance)** ([design section 12](../PHASE_B_DESIGN.md#12-closure-lock-credential-clock-card-and-one-format-2026-12-06)):
  - **Clock card:** geographic time zones resolved in the browser, board time and sync status.
  - **Lock button:** now a credential, with schedule, enable/disable, OK/KO/ALWAYS and single use.
  - **Pre-release compatibility code removed** (ADR-042): SKAP v7 and JSON schema 6 only.

  Verified:
  - host 79/79, the browser lifecycle and local CI core PASS at `6a9e8f4`; local CI core PASS again at `39210b9` (boot-confirmation fix);
  - static against the clock checkpoint: −1,952 B (ESP32), −928 B (C3).

  **Open:**
  - B6 (physical acceptance).

  **Bench (done):**
  - transition to SKAP v7 on both boards with `39210b9`; the boot-confirmation deadlock found by the first attempt is fixed there;
  - the final image measured on the realistic profile: no allocation failure; criterion 3 met by the ESP32 4/4 and the C3 3/4 (R1).

  See the [evidence](../evidence/phase-b/README.md#realistic-profile-on-the-final-image-realistic-profile-v7json).
- **Phase B closure corrections (2026-12-06, maintainer mandate after the Astra review)** ([design section 13](../PHASE_B_DESIGN.md#13-closure-corrections-2026-12-06)):
  - keypad suspension replaces `revoke_keypad`;
  - `no_rule` means no enabled rule;
  - SKAP v8 / schema 7 with keypad suspension and `rule_enabled`, and a strict restore;
  - single-use integrity (boot-seeded editor token, consistent views and backups, generation markers, no consumption while outputs cannot run);
  - strict POSIX time zone with an unknown local time instead of UTC;
  - boot confirmation retried.

  Verified:
  - host 79/79, the browser lifecycle and local CI core PASS at `c4c3bc8`;
  - static RAM and IRAM unchanged, flash +2,128 B (ESP32) / +2,184 B (C3);
  - both boards moved to SKAP v8 with settings, association and history preserved, checked across a reboot;
  - ADR-040 realistic profile (100 events and 10 min idle, HTTPS 2xx): ESP32 criteria 1–7 pass; C3 criteria 1, 2, 4, 5, 6, 7 pass and criterion 3 fails at 2,512 B (R1, with no allocation failure);
  - scoped save peak 28.4 KB (ESP32) and 18.7 KB (C3), 40/40 saves.

  [Evidence](../evidence/phase-b/README.md#adr-040-realistic-profile-on-the-closure-image).

  **Physical acceptance (B6, 2026-12-07):** passed on the ESP32 with `0cdae8c`; the three findings are fixed in `96d0757`. **Current candidate:** `f108e44` on both boards (ESP32 ELF `48bbc8ccbe54` on `ota_1`, C3 `e3340055dc1b` on `ota_0`, confirmed), installed by application-only OTA with settings verified. Local CI core PASS. Not verified: C3 real keypad path (R5), an enrolled unmapped credential, the scoped `localtime_r` counter.

  **Open:** B6 physical acceptance with the maintainer, including the extreme-stress profile and the C3 real keypad path (R5).
- **Phase B commits:** `6247665`, `9a61789`, `34949e9`, `2b92def`, `592ef06`, `80a827b`, `94105cf`, `67a5646`, `d6a2651`, `81d0c0c`, `6a9e8f4`, `39210b9`, `c4c3bc8`, `82ab5d0`.
- **B1 commits:**
  - `6fe573f`: caller-sized plan buffers, no Manual Test heap.
  - `7b0a1c0`: observation cache.
  - `d706f04`: HTTP 10 s start deadline after the TLS gate.
  - `4aab96e`: probe.
- **B2a commits:**
  - `3afef51`: golden SKAP digests from the B1 encoder.
  - `47d0be5`: consolidated design.
  - `5da9d20`: 48 B rule record.
  - `7431ad8`, `c1bc037`: save probe and its 1 Hz timeline.
- **Baseline tag:** `phase-b-baseline-pre-b1`.
- **Verified:**
  - −768 B static RAM per target.
  - No Manual Test plan allocation.
  - +0.8 KB boot-idle heap.
  - R4 fixed on both boards (HTTPS pairs 20/20 instead of 10/20).
  - Realistic profile without functional regression.
  - Host 77/77, CI 9/9.
  - Targeted verification (balanced A/B and bisection, 28 runs with identical work): no reproducible heap regression; baseline and B1 overlap on both boards. `local-access` with real keypad events: 1,888 → 4,968 B unused (ESP32).
- **Residual memory limits (unchanged by B1 and B2a, still open):**
  - R1: C3 minimum heap under realistic MQTT load stays below 8 KiB (3,200 B baseline, 632 B B1 in single 46 min runs; 5,316–10,560 B in the 8 balanced runs). Single-run minima vary widely on both images.
  - C3 save series (B2a evidence): single TLS-window drops of 10–12 KB with both images, minimum since boot down to 8,668 B (B2a) and 8,912 B (B1). Part of R1, not resolved.
  - ESP32: one B1 run reached 3,732 B minimum (largest block 9,216 B) in 7 B1 runs; not reproduced, not attributed.
  - R2 (extreme-stress allocation failures) and R3 (MQTT over TLS unverifiable) as in the [resource plan](../RESOURCE_PLAN.md#closure-and-residual-issues).
- **Verifications still missing:**
  - C3 `local-access` stack with real keypad events (R5: no keypad associated with the C3).
  - ~~Fragmented snapshot save path with a full profile on hardware~~: reached in the Phase B save series (one run per board, inferred path), 20/20 saves each, minimum 5,756 B (ESP32) and 19,356 B (C3), no allocation failure.
  - Long-duration and mixed-load acceptance of the complete Phase B (B6).
- **Stacks are not resized.** The measured `local-access` headroom (4,968 B unused on the ESP32) is not reclaimed until the C3 is measured and the maintainer authorizes it.
- **CI policy (2026-12-05):** about 168 GitHub Actions minutes remain until 1 January. Development pushes no longer trigger CI. Verify locally with `scripts/local-ci.sh core|full` and dispatch the workflow only at significant checkpoints (AGENTS.md "CI resource policy").
- **Budget:** net static RAM delta ≤ 0 B per target against `af36917`, checked by ELF comparison in every increment. Methodology: AGENTS.md "Resource-aware increments".

**Bench state.** Both boards run the Phase B candidate (`592ef06`) from `ota_1`, installed by application-only OTA and verified 2026-12-06. Original configurations are restored and verified (`scripts/s0-scenario.py <ip> verify`); their stored profile is now SKAP v6. No synthetic items remain. The time zone is `UTC0` on the C3 and `CET-1CEST` on the ESP32 (set by the maintainer after the Phase B runs). The C3 has MQTT disabled. B2a can no longer read the stored profile (ADR-042): rolling back needs a compatible backup restore.

| Board | Address | Slot | `running_offset` | ELF |
| --- | --- | --- | --- | --- |
| Relay ESP32 | 192.168.10.115 | `ota_1` | 2162688 | `a08fd2d7a223` (Phase B) |
| C3 SuperMini | 192.168.10.106 | `ota_1` | 2162688 | `778e5cafa068` (Phase B) |

Baseline builds for rollback (application-only OTA): `/private/tmp/skac-s0/023ece81db4e0861/4m-dev-v2/<target>/build`. B1 builds: `/private/tmp/skac-b1/...`. B2a builds: `/private/tmp/skac-b2a/...`.

**HTTPS test endpoint.** The bench network blocks public hosts. Use `S0_URL=https://ntfy.roblab.uk/v1/health` (read-only, 200).

## Closed — resource stabilization (ADR-040)

**Closed on 2026-12-05 by maintainer decision, with residual issues R1–R6** ([register](../RESOURCE_PLAN.md#closure-and-residual-issues)). Results are evaluated under the [two acceptance profiles](../RESOURCE_PLAN.md#acceptance-profiles). Criterion 2 is defined on the local path; allocation failures elsewhere are recorded separately. The record below is the historical log of the stage.

**Done**

- `04df2fa`: ADR-040, resource plan and single roadmap.
- `367ba79`: S0 diagnostics in `/api/system.resources`, and full-capacity host bounds in `test_access_view`. The configuration view needs 34,480 B and the backup 23,552 B. The host suite passed 77/77 and both target builds succeeded.
- `e0a339f`: Scenario script `scripts/s0-scenario.py` and C3 evidence in `docs/evidence/resource-s0/`.

**Bench state.** Both boards run S0 firmware from `ota_1` (`running_offset` 2162688):

| Board | Address | ELF | Revision before the synthetic profile |
| --- | --- | --- | --- |
| Relay ESP32 | 192.168.10.115 | `0c0c37e98309` | 22 |
| C3 SuperMini | 192.168.10.106 | `774cf20e0874` | 289 |

Synthetic `S0 synthetic` items are present while measuring. `python3 scripts/s0-scenario.py <ip> cleanup` removes them and leaves the original items untouched. Local copies of the pre-test history were taken. Manual Tests append history records.

**C3 S0 baseline at full capacity (64/64 credentials, 32/32 actions, real TLS).** Result of 100 iterations:

- No reset. All web reads and saves succeeded. No allocation failure on the local path.
- The minimum free heap was 248 B and the lowest sampled largest block 10,240 B. There were 515 allocation failures, mainly in `http-actions`, and every HTTPS request under load failed.
- After the run, the idle largest block was 21,504 B.
- The `console_sse` stack had 864 B unused.

Against the acceptance criteria, 3 (heap minimum) and 5 (`console_sse` stack) fail. Criteria 1, 2 (local path) and 4 (idle recovery) pass.

**ESP32 Relay S0 baseline at full capacity (128/128 credentials, 32/32 actions, MQTT up, real TLS).** Result of 100 iterations:

- No reset. No allocation failure on the local path.
- `GET /api/access` failed cleanly ("Not enough memory to read access configuration") 98 times out of 100.
- All 10 saves failed cleanly ("Not enough memory to prepare configuration"). The largest failed allocation was the 26,608 B full candidate.
- The minimum free heap was 200 B and the lowest sampled largest block 7,424 B, with 286 allocation failures.
- The `console_sse` stack had 648 B unused, `http-actions` 1,796 B and `access-history` 1,560 B.
- After the run, the idle largest block was 28,672 B.

Criteria 3, 5 and 6 (retry under load) fail. Evidence: `docs/evidence/resource-s0/esp32-tls-load.json`.

**Findings**

1. `example.com`, which chains to SSL.com TLS ECC Root CA 2022, and Google `generate_204` never completed HTTPS from the C3, even at idle. The cause is not isolated: certificate bundle or bench network filtering. The synthetic target is now the SwitchBot account host.
2. On the C3, a save tries a 17,392 B full candidate, which fails under load, and then falls back to small blocks. The saves succeed, so this is expected behavior.

**S1a (`407dc15`) measured on device**, after application-only OTA to `ota_0`. ELF `63c7bc266686` on ESP32 and `1b38ab72ea4c` on C3. Settings were identical across OTA. Same scenario, with the per-event read `/api/access/live`:

| Board | Per-event read failures | Allocation failures | Minimum heap | Lowest largest block | Saves failed | Idle largest after |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ESP32, S0 → S1a | 98 → 0 | 286 → 42 | 200 → 136 B | 7,424 → 7,680 B | 10 → 10 | 28,672 → 34,816 B |
| C3, S0 → S1a | 0 → 0 | 515 → 25 | 248 → 1,104 B | 10,240 → 7,680 B | 0 → 1 | 21,504 → 12,288 B |

S1a removes the configuration capture from events, as intended. The heap minimum still fails criterion 3. On the ESP32, every save during TLS still fails: the 26,608 B candidate and then the fallback. The C3 idle largest block after the run was lower. This may be fragmentation from the remaining overlap, and S1b and S2 must re-check it.

**S1c done.** The unused MQTT subscription registry and inbound dispatch are removed, saving 960 B of `.dram0.bss` per chip net. Both boards run it from `ota_1`: ESP32 ELF `d1eaa5055625`, C3 `f94106b0b0b2`. Settings are identical and MQTT is up on the Relay.

**S2a done (`6b3dcda`).** The configuration view and backup stream in fixed 2 KiB windows, with a revision check between windows. At full host capacity, requested heap went from 34,480/23,552 B to 2,240/2,048 B, and the output bytes are unchanged. Both boards run it from `ota_0`: ESP32 ELF `9bd7d32ac4c7`, C3 `a37c736e40b2`. Each board validated its own streamed backup as identical to the live profile.

On the ESP32, with a worst-case full `/api/access` read on every event, the S0 → S2a result was:

- Read failures went from 98/100 to 0/100, and allocation failures from 286 to 25. None were on the local path.
- The minimum heap went from 200 to 360 B.
- All 10 saves during TLS still failed cleanly. Each one tries the 26,608 B candidate and then drains the heap in the small-block fallback.

**S1b done.** Configuration edits, JSON restore and `.skac` validate/restore return a retryable `503` while an HTTPS action or cloud TLS session holds the TLS gate (`access_tls_busy()`). Actions keep heap priority, and no memory thresholds are needed. Both boards run it from `ota_1`: ESP32 ELF `df0ea48e4372`, C3 `e39780f26cbb`. Settings are identical.

Load scenario, worst case: 100 iterations with a full `/api/access` read on every event, run on both boards in parallel. All 10 saves were refused with `503`, and the scenario retried each one every 2 s.

| Board, stage | Allocation failures (local) | Minimum heap | Idle largest block after | Read failures | Saves | Retry attempts |
| --- | --- | --- | --- | --- | --- | --- |
| ESP32, S0 | 286 (0) | 200 B | — | 98/100 | 10/10 failed | — |
| ESP32, S1b | 10 (0) | 2,632 B | 25,600 B | 0 | 10 × 503 | 1–2, all succeeded |
| C3, S0 | 515 (0) | 248 B | — | — | — | — |
| C3, S1b | 1 (0) | 7,632 B | 19,456 B | 0 | 10 × 503 | 1–2, all succeeded |

Criteria 1, 2, 6 and 7 pass on both boards.

The remaining gaps are:

- **Criterion 3, minimum heap ≥ 8 KiB:** it fails on the ESP32 (2,632 B) and barely on the C3 (7,632 B).
- **Criterion 4, idle largest block ≥ 20 KiB:** it fails barely on the C3 (19,456 B).
- **Criterion 5, ≥ 1 KiB of unused stack:** `console_sse` has 652 B on the ESP32 and 856 B on the C3.
- **The 26,608 B candidate:** the edit path still requests it once per save. That attempt fails cleanly and the small-block fallback then succeeds, but every save on the ESP32 counts one allocation failure.

**Stack and edit-candidate fixes done.**

- **SSE stack:** the line batch and record buffer of `console_sse` moved from its stack into its per-stream context. Total memory is unchanged, and unused stack is now 2,408 B on the ESP32 and 2,656 B on the C3.
- **Edit candidate:** edits request the contiguous 26,608/17,392 B candidate only when the largest free block can hold it. Otherwise they go straight to the small-block path. The behavior is the same, but fragmentation no longer counts as a failed allocation.
- **Firmware:** ESP32 ELF `84c316a10018`, C3 `f856926c5f25`, both on `ota_0`.

The same load scenario now gives:

- **Allocation failures:** 6 on the ESP32 and 5 on the C3, all about 1.6 KB in `tcpip`. None are local.
- **Saves:** every refused save succeeded on retry.
- **Idle largest block after the run:** 20,480 B on the ESP32 and 22,528 B on the C3, so criterion 4 now passes on both.
- **Minimum heap:** 1,896 B on the ESP32 and 2,024 B on the C3. It varies from run to run, and the C3 had 7,632 B in the previous run.

Criteria 1, 2, 4, 5 (application tasks), 6 and 7 pass. Criterion 3 does not. The SDK `ipc0`/`ipc1` stacks (372/452 B) remain an observation only.

**Low-water attribution (ESP32).** Each single read was measured from a fresh boot; between reads, the board was rebooted by re-installing the same image over OTA. The raw numbers are in [`esp32-per-read-attribution.txt`](../evidence/resource-s0/esp32-per-read-attribution.txt). Idle free heap after boot is 47.5 KB, and during a load run it is about 38.8 KB, because of the SSE stream and open sockets.

| Consumer | Approximate cost |
| --- | --- |
| HTTPS action TLS | ~30 KB |
| Full `/api/access` read | ~14.5 KB |
| `/api/history` | ~12 KB |
| `/api/access/config` | ~12 KB |
| `/api/access/live` | ~11 KB |
| `/api/keypad` | ~8 KB |

The live read cost almost entirely came from the access-status cJSON tree, which was printed on every read. NimBLE already releases the ESP32 Classic-BT memory, so the ESP32's lower idle heap comes from the BLE controller's 56 KB reservation.

**S2b, part 1 done.**

- **Streamed status:** `/api/access/status` and the status inside the live and full views are now written directly. There is no cJSON tree, and output is byte-compatible: same keys, order and stable values on both boards. A host check compares the outputs array with the former tree.
- **Live read cost:** after the change, it no longer lowers the minimum (less than 6.7 KB).
- **Heavy reads during TLS:** the full view, configuration, history and backup export return a retryable `503` while an HTTPS action or cloud TLS session runs. The UI retries GET requests up to 8 times, 1.5 s apart, and a browser test covers this.
- **Firmware:** ESP32 ELF `e6e35b6ac29b`, C3 `335e0253378b`.

In the worst-case scenario, with refused reads retried as the UI does, both boards show:

- 0 allocation failures and 0 dropped HTTPS actions;
- every read and save succeeded;
- idle largest block after the run: 23.5 KB on the ESP32 and 34.8 KB on the C3;
- minimum heap: 4,732 B on the ESP32 and 2,956 B on the C3.

Criterion 3 still fails. The remaining overlap is TLS plus the light reads.

**Gate-serialized heavy reads (`2fd087f`).** The full and configuration views, history, backup export and `/api/keypad` now hold the TLS gate while they stream. If the gate is busy they return `503`, and the UI retries. An HTTPS handshake therefore never overlaps them, and an action waits for a read instead of failing.

- **ESP32:** criterion 3 passes, with a minimum heap of 11,924 B ([evidence](../evidence/resource-s0/esp32-gated-reads-load.json)). The firmware is ELF `efdd3b617cd6` on `ota_0`.
- **C3, before the RX cap:** one Wi-Fi RX burst during a handshake still dropped the minimum heap to 1,304 B, and the SDK `wifi` task failed one 1.7 KB allocation.
- **C3 RX cap:** isolation runs show TLS alone at ~25 KB on the C3 and ~30 KB on the ESP32. The single-core C3 cannot drain received packets during a handshake. Dynamic RX buffers are now capped at 12 (`configs/sdkconfig.defaults.esp32c3`; it was 32, about 51 KB). The C3 runs ELF `452e0e73951e` on `ota_0`, and OTA over the capped link takes 28 s including the reboot.

**Partial acceptance result.** Worst-case scenario: a full `/api/access` read, keypad and history on every HTTPS Manual Test, an SSE viewer, and a save every 10 events. Refused reads and saves were retried as the UI does.

| Criterion | ESP32 (100 events) | C3 (200 events) |
| --- | --- | --- |
| 1. No reset | pass | pass |
| 2. Zero local-path allocation failures (total also 0) | pass, 0 | pass, 0 |
| 3. Minimum heap ≥ 8 KiB | pass, 11,924 B | pass, 9,600 B |
| 4. Idle largest block ≥ 20 KiB after the run | pass, 38,912 B | pass, 32,768 B |
| 5. Application task stacks ≥ 1 KiB unused | pass | pass |
| 6. Refused operations succeed on retry | pass: 402 reads, 10 saves | pass: 793 reads, 19 saves |
| 7. Host bounds in CI | pass (77/77) | pass |

The SDK `ipc0` stack (372 B unused on the ESP32) is an observation only. The C3 evidence is [`c3-rxcap-load.json`](../evidence/resource-s0/c3-rxcap-load.json).

**Duration run passed (commit `ab07682`; ESP32 `efdd3b617cd6`, C3 `452e0e73951e`).** Both boards ran 100 events 18 s apart (about 37 minutes) and then 10 minutes idle, in parallel ([ESP32](../evidence/resource-s0/esp32-acceptance-46min.json), [C3](../evidence/resource-s0/c3-acceptance-46min.json)).

| Measure | ESP32 | C3 |
| --- | --- | --- |
| Resets | none | none |
| Allocation failures | 0 | 0 |
| Dropped HTTPS actions | 0 | 0 |
| Minimum heap since boot | 11,924 B | 9,600 B |
| Idle largest block after | 38,912 B | 32,768 B |
| Refused reads, all retried successfully | 480 | 446 |
| Refused saves, all retried successfully | 10 | 10 |

Client-free idle heap is stable between runs (ESP32 46,312 → 46,172 B, C3 57,400 → 57,960 B), so there is no progressive loss.

After this run:

- The UI retry window for refused reads became 30 s (`c5c1d16`), which covers queued actions with the maximum 10 s timeout.
- Both boards run HEAD from `ota_1`: ESP32 `c257dd6c6616`, C3 `22298d58dbe0`. The scenario matches the UI retry policy.

**Assisted acceptance with the maintainer (2026-12-05), extreme-stress profile.** Its required items pass on both boards; criteria 3 and 4 are recorded as observations (residual R2). Originally recorded as "not passed" before the profiles were defined. Same firmware on both boards, rebooted by same-image OTA (`ota_0`). Setup and restore are scripted: `scripts/s0-scenario.py <ip> prepare|restore|verify|ui`. The pre-session snapshot is kept untracked in `build/acceptance/`. Evidence: [notes](../evidence/resource-s0/assisted-acceptance-notes.txt) and the run files listed in the [evidence README](../evidence/resource-s0/README.md).

- **Scenario:** worst-case load (HTTPS Manual Test, three parallel reads and a save every ~5 s) for ~430 events. HTTPS goes to a working endpoint, the maintainer's ntfy health check, which returns 200. MQTT is up on both boards; on the C3 it was enabled for the test. During the load the maintainer pressed the keypad 3 times on the Relay, logged in to SwitchBot on both boards without pairing, and restarted the Mosquitto broker.
- **Passed:** no reset, and zero allocation failures on the local path. All 3 keypad events applied the GPIO pulse (Relay 1 clicked) and queued MQTT and HTTPS. The `local-access` stack has 1,896 B unused on the ESP32. Login showed the device list on both boards, and both boards reconnected to MQTT by themselves. Every refused read and save succeeded on retry.
- **HTTPS outcomes under load:** ESP32 434/435 responses (1 dropped); C3 467/470 (3 failed, at the time of its heap exhaustion). Exact causes are not isolated: there is no per-action reason counter.
- **Failed:**

| Criterion | ESP32 | C3 (MQTT enabled) |
| --- | --- | --- |
| 2. Zero local-path allocation failures | pass, 0 | pass, 0 |
| Allocation failures elsewhere (residual R2, not criterion 2) | 3 (`httpd`, 524 B) | 45 (`wifi`, up to 4,437 B) |
| 3. Minimum heap ≥ 8 KiB | 3,160 B | 164 B, already 5,632 B after the first event |
| 4. Idle largest block ≥ 20 KiB | 29,696 B, pass | 16,384 B |

- **Cause, by measurement:** on the C3, MQTT costs ~10 KB of idle heap (idle free 48.2 KB vs ~58 KB), which removes the margin measured in the earlier runs where MQTT was disabled. On the ESP32, the minimum dropped in three steps (iterations 250, 309 and 409) while the maintainer's steps ran; the run log has no timestamps per step, so the trigger is not attributed. Non-gated work (MQTT, saves, light reads) can still overlap a TLS handshake.
- **Ordinary use (5 min, one HTTPS action every 30 s):** 18/18 HTTPS responses and no new allocation failures. Median read latency is below 0.2 s, and 0.4–0.6 s for the full configuration. The worst case is 3.7 s, when a page load coincides with an HTTPS action and is retried. The maintainer found the UI responsive.
- **Not verifiable on this bench:** MQTT over TLS. The broker certificate is issued by the private Home Assistant Local CA, and firmware trusts only the public bundle. A custom CA, or an opt-out of verification, is a product decision. The MQTT TLS handshake is also not serialized by the TLS gate. The bench network blocks public hosts, so a public test broker or endpoint is unusable.
- **C3 keypad:** the C3 does not receive the keypad's events (stale association). Its GPIO path was exercised with a synthetic pulse Manual Test.
- **Restore:** original configuration, MQTT settings and the HTTP action details digest are identical on both boards (`verify` passes). The first C3 restore wrote the untouched Lock entry name; this was fixed by a Lock delete and by limiting `restore` to remapped credentials. History records from the session remain.

**C3 duration run with MQTT enabled (2026-12-05, firmware `22298d58dbe0`, now on `ota_1`).** Same parameters as the earlier 46-minute run, which had MQTT disabled: 100 events 18 s apart plus 10 minutes idle. HTTPS went to the working endpoint, and synthetic GPIO pulse and MQTT Manual Tests ran every 5 events. Configuration was restored and `verify` passes. [Evidence](../evidence/resource-s0/c3-mqtt-46min.json).

| Measure | MQTT disabled (earlier run) | MQTT enabled |
| --- | --- | --- |
| Resets | none | none |
| HTTPS responses | (endpoint returned errors) | 100/100 |
| Allocation failures, total (local) | 0 (0) | 7 (0), all in `wifi`, at most 124 B |
| Minimum heap | 9,600 B | 3,200 B; 6,960 B already at the first event |
| Idle largest block after | 32,768 B | 16,384 B, unchanged from the first event onwards |
| Refused reads and saves | all retried successfully | all retried successfully |

With MQTT enabled, the C3 fails criteria 3 and 4 at the realistic event rate (residual R1), and records 7 allocation failures outside the local path; criterion 2 (local path) passes. All functions still worked: no HTTPS loss, no local failure. The first event runs three concurrent Manual Tests, which each allocate a 2,608 B plan, together with the first TLS handshake after boot.

**Action engine assessment for Phase B:** [ACTION_ENGINE_EVOLUTION.md](ACTION_ENGINE_EVOLUTION.md). The engine is an adequate base. The recommendation is to integrate plan-bound and rule compaction into Phase B instead of anticipating S3.1. It is to be merged with the independent review into one architecture decision.

**Outcome:** stabilization closed by maintainer decision (ADR-040 closure). S3.1 moved into Phase B, S3.2 excluded.

Bench notes: the Mac's `/dev/cu.usbserial-A50285BI` is not wired to either board's console, so reboot a board for measurements with `scripts/ota-update.py <ip> <build> --same`. That re-installs the same image application-only and preserves settings. Both boards now run `ota_0`.

## Current baseline

The distribution baseline is the [private candidate `7bc077c`](BETA_CANDIDATE_7BC077C.md). Both native builds and the installer passed private CI. The physical evidence below predates that packaged candidate.

ESP32-S3, ESP32-C6 and ESP32-C5 are build-validated separately with the pinned SDK and shared layout. Their hardware acceptance is pending. [ESP32-S3](../evidence/ESP32_S3_QUALIFICATION.md) · [ESP32-C6](../evidence/ESP32_C6_QUALIFICATION.md) · [ESP32-C5](../evidence/ESP32_C5_QUALIFICATION.md)

Firmware checkpoint `7827276` on `feat/touch-beta`. ESP-IDF v6.0.3 builds for **ESP32 and ESP32-C3** using the `4m-dev-v2` layout. The [private CI run](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46735461788) passed host ASan/UBSan and both native builds. The local host suite passed **72/72**. Browser tests against the embedded HTML use synthetic APIs. See the [roadmap](../ROADMAP.md) for the next acceptance steps.

| Area | Implemented and automated evidence | Hardware evidence and open scope |
| --- | --- | --- |
| Setup and Touch | Optional HTTP auth, recovery AP, asynchronous Wi-Fi scan, configurable NTP and account-matched association. Supported native verification, per-device pairing generations, credential and Lock handling. Tests cover faulted AP startup, scan ownership, setup JSON and authentication. | C3 bench AP/STA/auth, association, fingerprint and battery were observed. Relay login and ordinary setup have also succeeded on the bench. Repeatable populated/long-uptime setup, PIN/NFC/Lock acceptance, restricted-network NTP recovery and two physical keypads remain open. |
| Access and GPIO | ADR-033 board templates, installation outputs, actions and authorization are separate. Default-deny planner, ordered actions, pulse timing, idle-state preservation and saved Manual Test have host coverage. | Both devices report healthy access state and inactive commanded outputs after OTA. The maintainer has reported functional Relay tests. Isolated electrical boot/reset behavior, full native mapping/action timing and outage acceptance remain open. |
| MQTT | Optional worker, online-only QoS 0, non-retained submission with original age and revision checks. The fixed Manual Test drops its own edit lease before enqueue. Deterministic CTest covers early/late worker scheduling, revocation, action deletion/reordering, expiration and disconnect, and fails on `228a8e2`. | On the earlier `19fe1b6` build, the maintainer observed a keypad-triggered broker action. Console and counters exposed manual drops. The Relay reconnected to MQTT after the corrected OTA. Physical repeat testing of Manual Test remains open. [Investigation](../evidence/MQTT_RUNTIME_INVESTIGATION.md) |
| HTTP actions | Consolidated Phase A uses inline or exact-size immutable request storage, SKAP v5/v4 with v1–v5 readers, redacted restore, scoped large JSON saves, UTF-8 counters, and one unified automatic substitution engine across HTTP Body, HTTP custom header values and MQTT Payload supporting `${event_id}`, `${credential}`, `${keypad}`, `${method}` and `${timestamp}`, backslash escaping, explicit Text/JSON escaping modes, original UTC ingress timestamps and revision/generation-consistent metadata. The single eight-entry worker retains request data through cleanup and keeps revision, freshness and Wi-Fi generation checks. Admission caps saved HTTP content at 8192 bytes and reserves worst-case space for existing profile capacities. Earlier valid over-budget profiles and obsolete templates load safely at boot without blocking startup or corrupting settings. Sanitized host fixtures (77/77 ASan+UBSan) and packaging tests (15/15) cover storage, rollback, substitution, escaping, header injection, queue and worker failures. A revision-checked editor reloads saved request details, keeps Bearer tokens write-only, removes the MQTT expand toggle and adds contextual template help. Browser tests and all five ESP-IDF v6.0.3 targets plus both private installer bundles pass CI. | Consolidated Phase A software complete; isolated hardware acceptance pending. See [resource measurements](../evidence/HTTP_ACTION_RESOURCES.md) for measured and calculated bounds. |
| State and diagnostics | Compact banked access persistence and backup/restore, reviewed device settings, persistent paged history, SSE and source-scoped local removal. Fault injection covers failed history clear/retention writes, rollback and transaction cleanup. | Bench settings persistence, SSE and compatible OTA are exercised. Maximum populated profile under mixed load, power-interrupted history/settings operations, replacement restore and deliberate remove/reassociate acceptance remain open. |
| Firmware delivery | Application-only OTA, chip/layout checks, healthy-local-boot confirmation and local Web Serial package for both targets. | Both boards accepted the current OTA. Earlier C3 evidence includes pending-image rollback and rejection of invalid input. The private installer was rendered locally with matching manifest/asset downloads. First browser USB flash on spare boards and distribution review remain open. |

Latest OTA bench verification of `7827276` used application images only. Each restarted into `ota_0` at `0x40000` in state VALID and returned to the LAN. Paired device references and generations, access revisions and configuration counts matched the pre-update observations.

| Bench device | Target / running ELF SHA-256 prefix | OTA image size | Access revision |
| --- | --- | ---: | ---: |
| Relay AC X2, 4 MB | ESP32 / `84aca6d197b3` | 1,342,048 B | 99 |
| SuperMini, 4 MB | ESP32-C3 / `8dfca51f6078` | 1,427,552 B | 287 |

Stability work includes bounded configuration snapshots and direct boot loading, durable pairing generation reconciliation, smaller cloud/HTTP peaks, BLE readiness and advertising recovery, asynchronous Wi-Fi scan, recovery AP rollback on DNS/Wi-Fi failure, persistence-first history administration and optional MQTT startup isolation/reconnect. Keep detailed measurements in [firmware stability](../evidence/FIRMWARE_STABILITY.md) and [Touch stability](../evidence/TOUCH_STABILITY_INVESTIGATION.md).

All five audited RAM improvements are implemented. The console and MQTT queue reductions total **10,240 B per target** when the MQTT queue exists, measured from the ELF layouts. History, Touch backup metadata and live output JSON savings are synthetic fixture measurements. Both boards also have physical idle/concurrent web/SSE heap readbacks at earlier checkpoint `19fe1b6`. The measurements have different pre/post uptime and workloads, so they describe observed headroom. The latest OTA boot proof is not a repeat of that heap experiment. [RAM audit and measurements](../evidence/RAM_EFFICIENCY_AUDIT.md)

### Configurable NTP

`b42588f` adds a hostname or IPv4 NTP setting to Wi-Fi & AP and to redacted device settings backup. Old installations use `pool.ntp.org` when no NVS key exists. The existing Wi-Fi worker owns SNTP after station IP acquisition, reapplies changes and restarts synchronization on reconnection. The SwitchBot login worker only waits for a valid clock before verified HTTPS. The normal local access and history fallback paths are unchanged.

Validation on this branch: 62/62 host cases passed, including simulated missing and recovering clocks, NVS persistence failure, private IPv4 and hostname settings, reconnect and server changes. Focused backup coverage checks the exported field. The embedded browser regression exercises review and save of the NTP field and compatibility with older backups. ESP-IDF 6.0.3 builds passed for ESP32 and ESP32-C3. The NTP increment has no physical measurements yet. Validate UDP 123 on the configured LAN server, initial synchronization without SwitchBot login, then login with a valid clock and recovery after unavailability.

## Historical checkpoint records

The entries below describe their original builds and tests. Earlier limits, design names and claims of unfinished features apply to those checkpoints. Use the current summary above and [API contracts](../API_CONTRACTS.md) for the active behavior.

## Previous checkpoint — V1-31 configuration memory follow-up

Measured read-only on the C3 SuperMini running `124c46c` (normal BLE/Wi-Fi, `/api/access/status` heap fields): idle free heap 50.7–51.4 KB with a 27.6–40.9 KB largest block; one open UI client 43.4 KB / 19,456 B; two clients (Keypads + Diagnostics) about 43 KB / 11,264–11,776 B. With two clients, backup export (`GET /api/access/backup`), settings export and a stale-revision edit probe all failed with out-of-memory errors; idle, all succeeded. Every failure left settings unchanged.

Fixes (no format, API or UI change):

- Compact backup export now reuses the `124c46c` lock-scoped 496-byte block capture (`access_view_backup_write`). It captures the whole encoding before sending the first byte, so it never sends partial output. The C3 maximum profile (64 credentials, 68 rules, 32 actions, 8 outputs, 4 keypads) encodes to 15,213 B in 31 blocks. The ESP32 maximum is 22,573 B (limit 24,576).
- Settings export metadata and the restore target check read target/revision under the settings lock instead of copying `access_settings_t` (17,392 B on C3).
- Device JSON restore no longer allocates a second 17 KB profile next to the edit candidate. The manager restores directly over its private candidate (`access_settings_restore_edit`) with the same checks. The in-place edit API still leaves its argument untouched on failure.

At this earlier checkpoint, every edit and compact restore required one 17,392-byte candidate. That works with one UI client (19.4 KB largest block). With two clients it fails cleanly with “Not enough contiguous memory… existing settings were not changed.” A permanent 17 KB reservation was rejected: Touch account association needs a 16 KB TLS input buffer plus a 4 KB output buffer and handshake memory, and with the UI open the free heap would drop to about 26 KB. The C3 maximum JSON export (21,999 B) exceeds the 8 KB C3 request limit, so large C3 restores use `.skac`, as before. History retention already checks its ring against the largest free block.

Evidence is host-only: `access_view` covers the maximum profile byte-for-byte against `access_persist_encode`, a decode round-trip, every write failure and every allocation failure (no partial output, no leaks). `access_lifecycle` covers candidate restore equivalence with the edit API, pairing-set and re-paired conflicts, and invalid snapshots. 53/53 host tests and both native builds pass. With maintainer authorization, application `b594305` was then flashed app-only to the active ota_0 (0x40000; the partition table matched; NVS was not touched). The keypad, all 4 credentials, the actions, the output and revision 244 were preserved. Within 90 s of boot, with two UI clients open, backup export, validate, settings export and the edit probe all succeeded, with a 23.5–26.6 KB largest block. The original failures occurred after long uptime, so the two-client edit result still needs a long-uptime check.

## Previous checkpoint — keypad page loading fix

On the C3 SuperMini (app `9382294`), Keypad detail sometimes showed no saved credentials until a keypad event arrived. Root cause: the SKAC adaptation of the BBB HTTP server kept `max_open_sockets=4` but dropped BBB's `lru_purge_enable=true` (BBB `components/web_manager/web_manager.c` at `bf5822b`). Browser keep-alive connections plus the SSE stream used every socket, so startup requests could stall, and the sequential UI startup never reached `/api/access`. The fix restores LRU purge (direct BBB parity). In the UI, GETs now time out after 15 s, startup steps are independent, and the live poll retries access loading until it succeeds. A lifecycle assertion covers the retry; it fails without the fix. Recent keypad events (volatile diagnostic records) moved from History to System → Diagnostics. Credential labels in events and on the keypad overview use the default-name format. The Keypads overview is a compact aligned list (one row per keypad) instead of half-width nested cards, and the keypad detail summary is a single meta line with status badges. The browser fixture now honours the history `device` filter like the firmware. A second, independent cause was found on the device: `/api/access` copied the whole `access_settings_t` (17,392 bytes on ESP32-C3) into one heap block. A failure-path log showed `free_heap≈44 KB` but `largest_block=16384` (sometimes 12,800), so the request failed intermittently with “Not enough memory…” until the heap defragmented (~30 s). `access_view_write` now serializes the configuration under the existing settings lock (CPU only, no network I/O while locked) into 496-byte blocks, then releases the lock and sends them. Only the few board/device fields needed afterwards are copied. While access is unavailable the keypad page shows “Loading credentials…” or the error, not the misleading empty-state prompt. Host test `access_view` covers multi-block output.

Physical evidence (C3 SuperMini, authorized app-only flash at the verified active ota_0 0x40000, NVS preserved, Wi-Fi reconnected): with the previous build, 2–3 of every 4–6 overview→Open runs showed no credentials for ~28 s, logging the fragmented-heap failure. With this build, 8/8 sequential runs plus 3 parallel browsers rendered all 4 saved credentials in 250–750 ms, with no failure in the serial log and no keypad event presented. Backup export/restore (`device_backup`) still copies the full settings structure; it is used rarely, but on C3 it can hit the same limit. Tracked as a follow-up.

## Previous checkpoint — frontend design and credential editor usability

UI-only increment on `feat/touch-beta`; ADR-033, native APIs and storage formats are unchanged. System is split into exclusive subpages with deep links and browser history; cards follow their natural height, forms keep a readable width and tables use a wider content grid. Destructive controls are small outlined buttons in separated danger rows; the theme switch moved to the status bar. History shows compact two-line timestamps and pagers. The Wi-Fi handoff page uses the shared palette and a state-coloured status panel (a failure is no longer shown in a success colour). Credentials open with an editable default name (`PIN 11`, `Fingerprint 12`, `NFC 1`, `Lock button`) that never authorizes or selects actions; new actions suggest a name from type and output. The visual-evidence runner's stale theme key and its error-scenario history wait were corrected (it previously timed out). Validation is recorded in the commit/PR; nothing was flashed.

## Previous checkpoint — embedded interface review (2026-11-29)

On `feat/touch-beta`, `8b6a99c` aligns Wi-Fi handoff with the selected theme. `df927d3` brings keypad detail, credentials, history and System onto the shared responsive layout. Outputs and manual Test use existing configuration and runtime reports to indicate availability. ADR-033, the native APIs and storage formats are unchanged.

The 53 sanitizer host tests and isolated Chrome lifecycle suite passed. Both pinned ESP-IDF builds completed (ESP32 app partition 25% free, ESP32-C3 21% free). This increment was not flashed. The browser fixture and screenshot runner are under `tests/browser/`; generated images are local review artifacts.

## Previous checkpoint — four configuration domains and product UI (2026-11-29)

ADR-033 is implemented: board template = how the board is built; outputs = what is connected; actions = what outputs do; keypads = who triggers actions. The schema-4 board template has no outputs; installation outputs have `output`/`delete_output` operations and a dedicated Outputs page (table with polarity, logical ON/OFF, commanded HIGH/LOW, SSE badges, create/edit/disable/delete). Actions is a table with in-row two-step Test, Edit and Delete; manual runs keep history origin `manual_test`. Navigation is Keypads, Outputs, Actions, History, System; System holds Hardware, Wi-Fi/AP, MQTT, Authentication, Backup, Firmware/OTA and Diagnostics sections, and old `#wifi`/`#mqtt`/`#hardware` links redirect. Binary SKAP v2 storage already kept outputs apart, so no NVS migration/erase is needed; schema 1–3 JSON restores keep outputs, actions, durations and mappings. The `action`/`credential` edit operations now validate before mutating (the earlier `access_lifecycle` CI failure).

Validation (synthetic and compilation only, no device flashed, no physical output or relay validation):
- **53/53 sanitizer host tests passed** (`scripts/test-host.sh`, ~60 s), including output create/rename/disable/delete, dependent-action and template-removal conflicts, template-with-outputs rejection, schema 3/4 export/restore and unaffected-state preservation.
- The isolated Chrome lifecycle suite passes against the embedded HTML and synthetic API, including the flows above, live SSE state and 320/390/1280 px layouts; desktop, mobile and dark-mode screenshots were reviewed.
- Pinned ESP-IDF v6.0.3 `4m-dev-v2` builds pass for ESP32 and ESP32-C3 with no warnings: ESP32 `skac.bin` **1403264 bytes** (26% app partition free), SHA256 `44fed38ab9c5eb3617ef6601ac6ef6126968b57665a2b624ad69f632161bec47`; C3 **1487408 bytes** (22% free), SHA256 `26eb4610f8785881a2f63084fb92e2fe1d2f79933f46704215e3496fa8d0acbb`.

## Previous checkpoint — template authority corrected (2026-11-29)

The maintainer's template/GPIO correction is implemented (ADR-031). LED and recovery button are optional `led`/`button` roles inside the editable board template; the separate controls/live operation are removed. Old checkpoint JSON is import-only. Removing the template releases its roles after outputs are removed. Hardware changes preserve unrelated credentials/actions; output wiring still needs explicit review. No compiled board profile or discretionary strap/JTAG/UART blacklist remains. The SDK's real capabilities and active flash/PSRAM/peripheral ownership are validated, with an explicit reason beside unavailable output choices. ESP32-C3 builds use the native USB console; UART20/21 can be declared by the template. ROM/bootloader levels and external wiring still require electrical validation.

Validation: **51/51 sanitizer host cases passed (69.33 s)**, including template roles, malformed/conflicting input, scoped removal, legacy import and grant preservation. The actual embedded HTML passes the isolated Chrome lifecycle suite, including dirty JSON, role add/remove, and visible disabled-pin reasons. Native ESP32 and ESP32-C3 builds pass without warnings. Settings/core sizes remain **17368/9992 bytes** on C3; the reservation policy adds one 64-bit field to transient policy data, no profile array or task.

The authorized C3 normal OTA reached **ota_0 / 0x40000, VALID** and retained Wi-Fi/auth/MQTT, the current local credential and Touch association. The maintainer-requested SuperMini template was then applied: LED8 active-low, recovery input9 active-low, exposed pins unchanged, board reservations empty. The runtime reports **11 relay choices: 0,1,2,3,4,5,6,7,10,20,21**, without platform exclusions on those pins. No relay output/action was created or activated. All ordinary comparisons stayed in memory: no device backup, NVS erase, partition write or Mac network change. Heap sample: **53132 free / 40960 largest / 27952 minimum**, compact profile **81 bytes**. Visible LED behavior, a physical button hold, post-role-save reboot, relay waveforms and ESP32 hardware are not claimed.

Images: ESP32 **1382080 bytes**, SHA256 `6315e7c3dc960d6df277bd3d3a4c2e886912cf48a1130577f68ee9e46312aa1f`; C3 **1465168 bytes**, SHA256 `bc4288da093379088627d1b3b0d304384d63424d1dbb9afa3630d0b3ebcf87cb`.

This closes the bounded template/GPIO correction. Remaining beta acceptance is physical credential methods/relay/broker/outage behavior, persistence/power interruption and second-keypad concurrency; see OPEN_QUESTIONS.md. Physical keypad credential management is outside current scope. See [the research record](KEYPAD_MAINTENANCE.md). The older evidence below is chronological history; rejected UI/pin policies are superseded.

## Previous checkpoint — optional peripherals and reviewed restore (UI/pin policy superseded)

Implemented LED/recovery-input GPIO and polarity editing/removal, board/SoC/conflict validation, backward-compatible profile serialization and runtime driver. Both roles default to unassigned. The driver has bounded state and shares the existing worker; only the existing SDK event task performs recovery AP work. Debounce is 50 ms and hold is three seconds, once per release/press; boot-held inputs and clock regression require release before arming. Recovery preserves settings/login. LED/button-only edits preserve unrelated relay grants; hardware transition errors remain conservative faults. Classic ESP32 input-only pads require external bias, and protected SuperMini GPIO8/9 remain unavailable.

Device settings file schema 2 now offers reviewed per-section Wi-Fi/AP/MQTT/admin restoration through the actual existing forms/write APIs, plus compact access restore. Selection makes no changes, prepared identities/passwords survive delayed refreshes, imported enabled/renamed administrators require a fresh confirmed password, and ordinary auth disable ignores hidden mismatched drafts. Passwords/pairing keys are excluded, secrets in imports are rejected, and module saves are independent rather than an atomic clone. Disabled MQTT can persist all broker fields without connecting. Older files retain compatible access restoration.

Validation: **51/51 local sanitizer host cases pass**, including synthetic driver/state, exact-source recovery-event lock/age checks and MQTT disabled/persistence/failure/zeroization tests. The portable copy adapter in the new MQTT harness avoids reliance on host-specific `strlcpy`. Reproducible browser tests pass direct Hardware entry, peripheral create/remove, dirty forms/original revisions, reviewed restore, password re-entry/confirmation, disabled-auth recovery, late MQTT GET and scan-selection preservation, plus mobile layouts. Both pinned native builds pass without warnings and retain the editor/codec stack guards. These are not physical role/relay proofs.

Actual authorized C3 normal OTA reaches **ota_1 / 0x210000, VALID**. All prior access-profile fields and Wi-Fi/auth/MQTT/Touch metadata are preserved; an unassigned disabled MQTT action survives update and is deleted. Saving unassigned peripheral roles passes, no roles are enabled, and the controller's existing zero-output configuration remains zero. No backup, erasure, partition rewrite, network change or physical actuation occurred. Final free/largest/minimum heap sample is **52892/40960/31268 bytes**, settings/core **17368/9992**; the compact profile is **81 bytes**. Physical LED/button/wiring, populated load, outages and power cuts remain open.

Normal images: ESP32 **1386240 bytes**, SHA256 `8e02506baf6b035bb6746e3dee1b46a33283d0159d3e9ecac409c871c25146a2`; ESP32-C3 **1472992 bytes**, SHA256 `2cb1b4ba87ee97b5e978c0664c6e6071596975a24ab6f07871d8ec149a8b0e95`. Source snapshots match, both lab options are OFF and the private local installer is regenerated.

## Earlier quality correction evidence

### Quality and C3 memory correction — 2026-11-28

ADR-029 supersedes earlier unconditional 128-credential/32-rule, RAM-only history and JSON-blob storage descriptions. Current limits are **64 saved credentials + four Lock assignments / 68 rules on ESP32-C3**, and **128 + four / 132 rules on ESP32 and default host tests**. Both retain 32 shared actions, four actions per assignment, eight logical outputs, four associations/three BLE links and a 128-action core plan. These are software limits, not full-load hardware certification. Live discovery retains 32 recent source-scoped observations and evicts the oldest; saved mappings remain persistent.

The correction completes local credential/output/template deletion, output/action enable controls, source-scoped revoke and dependent-assignment errors. Disabled outputs transition inactive and release their GPIO; native filtering preserves unrelated enabled actions without creating a global output fault. Original monotonic ingress age is checked against a two-second admission budget and configuration revision. Optional MQTT uses online-only, non-retained QoS 0 submission, busy/deadline/revision checks and queued/submitted-unconfirmed/dropped counters; there is no delivery or exactly-once claim.

Configuration reads stream JSON outside the local execution mutex. Primary access backup/restore is a streamed `.skac` profile, bounded to 24 KiB, with target, pairing-generation, revision and hardware checks; a validation-only route makes no changes. Legacy JSON request bodies are limited to 8 KiB on C3 and 40 KiB on ESP32. The compact access store uses two banks of 2048-byte NVS chunks, staged schema/CRC readback and an authoritative manifest. Corrupt manifests never reopen legacy state. Legacy JSON loads read-only during startup; edits are blocked while firmware awaits boot verification, preserving the prior image's settings during automatic rollback. The first later explicit save migrates to compact storage. Ordinary backups exclude Wi-Fi/admin/broker passwords, tokens and pairing keys; the separate redacted device-settings envelope labels its nonrestorable sections explicitly.

Per ADR-039 the NVS slots are the only history archive; RAM holds the queue, slot index and one temporary page, and 64/128 depend only on NVS headroom. Superseded description: Persistent access history defaults to 32 records; 64/128 are resource-gated. An independent zero-wait eight-item queue and lower-priority worker batch NVS slots every ten seconds. Records retain immutable labels, source/generation, boot/sequence, action IDs and per-action outcomes, with explicit wall-time validity. HTTP pages contain eight records. History wire v2 is 248 bytes and reads legacy 232-byte v1 slots; old action IDs/outcomes remain unknown. RAM records are 232 bytes; selected rings use 7440/14864/29712 bytes for 32/64/128 entries. Queue loss, pending saves and storage errors are reported; sudden reset may lose the pending tail. No flash-wear or power-cut guarantee follows.

**Latest actual C3 result:** authorized normal OTA ends in **ota_0 (0x40000), VALID**. Temporary unassigned action create → persist/reboot → delete passes, without activating access outputs; the existing configured **GPIO10** output and saved Wi-Fi/authentication/Touch association are preserved. There are no configured credential/rule authorizations and no access actions were executed. The status sample reports free heap **53128**, largest block **43008**, minimum free heap **31832** bytes; settings **17368**, core **9992**, plan **2096**, executor **560** bytes. This is a baseline sample, not a maximum-capacity/concurrent-setup measurement. This earlier sample is retained as a baseline; final integration and resource evidence follow below. Always read `/api/system.running_offset` before USB maintenance; the sampled slot is not a permanent offset.

Focused host sanitizer evidence covers target-sized policy limits, streamed JSON equivalence/write failures, compact serialization, source/generation isolation, original-age/deadline handling, disabled outputs, history v1/v2/action-outcome codecs and native-budget mocks. Extracted OTA fault tests cover reboot-task allocation before staging, pause/begin/write/finish failures and success. These are synthetic tests. Current isolated browser fixtures pass streamed-envelope handling, stable credential-row DOM, retained unsaved names, eight-entry history next/previous pages and queued-unconfirmed MQTT outcome text, dirty hardware-template drafts, disabled action creation and widths 320/390/1280. Native C3 validation-only streaming accepts decoding a synthetic 14634-byte profile containing 64 credentials, 32 actions, four keypads and all four Lock assignments (68 selectors), then rejects its unassociated pairing set as expected; no configuration, output or action was applied. This proves scoped decoding/rejection, not populated running capacity. The final integrated host suite passes 47/47 (57.50 seconds), including the persistence transaction test and post-review profile validation. An added extracted-production-helper transaction test passes staging-write failure, staged CRC corruption, applied/lost manifest ambiguity, active-bank preservation and cleanup ordering in a typed in-memory NVS model; it is not native NVS or physical power-cut evidence. Both integrated ESP32/C3 normal builds pass without warnings at this check. The expanded local suite and post-review normal image are validated below; physical acceptance remains scoped separately.

Linux CI follow-through: GCC rejected two synthetic test-fixture defects missed by AppleClang: misleading indentation in the NVS budget mock and an overlong UTF-8 output label. Both fixtures are corrected with explicit bounds and valid UTF-8 truncation; no warnings are disabled and no firmware changes are involved. The two affected sanitizer tests pass locally; remote rerun is tracked on the PR.

Final normal-image integration: both targets compile without warnings; the local browser regression is reproducible with `node tests/browser/lifecycle.mjs`. An actual post-OTA action deletion exposed a profile-sized stack local in `access_settings_edit`: the C3 frame was 18112 bytes against an 8192-byte HTTP task. Moving legacy JSON's private restore profile to heap reduced the measured C3 editor frame to **752 bytes**. Native editor/codec compilation now rejects frames above 2048 bytes. A USB recovery reset was needed after the failed request; no NVS/partition/bootloader operation or board backup was performed. This failure was fixed rather than treated as successful compilation evidence.

The corrected normal C3 image reaches **ota_0 / 0x40000, VALID**. The previously saved disabled, unassigned action survives OTA with every access-profile field preserved; Wi-Fi/authentication and Touch address/generation comparisons pass. Subsequent disabled-output creation, dependent deletion rejection, action deletion and output deletion pass, and all owned synthetic entities are removed. A test assertion initially expected “used” instead of the correct “assigned” dependency response; the corrected continuation passed. Existing board/GPIO10/output/action/mapping/device configuration is retained, with zero access authorizations and no physical action activation. The final sample is free/largest/minimum heap **53024/40960/28240 bytes**, settings/core **17368/9992**, compact access payload **94 bytes**. This is a baseline plus CRUD/OTA test, not full-capacity running or electrical validation.

Final images and private regenerated installer: ESP32 **1367696 bytes**, SHA256 `4c816a55bb422c28d516a5fef2b401bed5b49bbf22cc61a429844c46113cc28e`; ESP32-C3 **1454512 bytes**, SHA256 `8b4cf4df5d338a619667aac06989d8de70d1c01542dc95e4cd0a0ef4d0c2f98d`. Both lab options are OFF. Application source snapshots match local source; served C3 HTML matches the embedded page. The installer remains local/private, with no Pages deployment or release.

Still unproven: actual relay wiring/polarity/boot behavior, physical MQTT outcomes, fresh complete credential-method coverage, router/broker/network outages, second-Touch concurrency, populated-capacity peak memory, power cuts/flash wear and long-run stability. A manufacturer credential reference can be reused within an unchanged pairing; local revoke and explicit revalidation are provided, without claiming automatic detection or cloud credential metadata. No production access system was actuated, no NVS was erased, no board backup or Mac network change was made.

## Historical implementation evidence

The sections below preserve results from earlier increments. Their image hashes, resource limits and “current” wording describe those increments; the current section above and ADR-029 govern the integrated source.

## Runtime board template correction — earlier checkpoint

The previous firmware was already built per chip/layout, not per SuperMini board. The missing requirement was the runtime board layer: relay assignment implicitly declared GPIO exposure, and the template was relay configuration rather than board data. ADR-028 supersedes those template claims below.

Implemented schema-2 board metadata (name, target, exposed GPIO, board-reserved GPIO), backend restriction by board/chip intersection, no choices for an unconfigured board, a dedicated Hardware page for board and logical output wiring, and Actions using named logical outputs with no GPIO selection. Template JSON rejects output/action/timing fields. Profile schema 2 persists board data separately; legacy schema 1 migrates only already assigned pins, preserving outputs/actions/credentials and not guessing the rest of the board. Existing validator/executor reused; no dependencies, board build profiles or firmware pin lists added. The fixed profile grows only by the bounded board record (name plus two 64-bit masks and a configured flag), with no new task or queue.

Validation: focused ASan/UBSan hardware/executor/local_http/access_settings tests pass 4/4 (0.27 s final), including no-board denial, multiple same-chip profiles, invalid/duplicate/excluded/reserved pins, output/action preservation, old-profile migration, serialization allocation failures and roundtrips. Browser checks pass Hardware/Actions separation, board-only text schema, two runtime profiles with filtered pin choices, stale draft preservation and widths 320/390/1280. Both pinned ESP32/C3 native builds pass. Physical electrical compatibility, optional LED/button roles and a verified full SuperMini template remain unvalidated. The actual C3 update preserves the existing configured output, actions, credential labels, association and Wi-Fi/admin settings. No synthetic board was applied and no output/action was created for testing. Initial migration verification isolated a device-label normalization discrepancy: replaying the fallback “Lock button” text stored it as a name. Fixed in the decoder, with exact device identity/generation/raw-label roundtrip regression. Hardware update checks use equivalent displayed names when crossing from the older faulty decoder; saved named credentials/output wiring are compared unchanged. Final images: esp32: 1319856 bytes, SHA256 `e3f39f5fcbe90cfcbb2fc815d20e73355559a79b11507e0940d315dd3639b660`; esp32c3: 1406192 bytes, SHA256 `b195c37409827b334d602f7bfd48f8daa1619a93510f50f19b5fd383be577664`. The private installer has been regenerated with these images.

## Keypad removal and text hardware templates

Added controller-local Remove keypad on its dedicated page, scoped credential/Lock/name/history cleanup, BLE session disconnection/key clearing, preserved unrelated devices/shared actions/output definitions/Wi-Fi, and an authoritative empty association table when the last keypad is removed. Access revocation persists first; failed key-store cleanup leaves a visible retry with mappings possibly already revoked. No physical keypad credentials/account data are deleted. Pairing-generation high-water is retained across removal and reserved before physical association writes. Pre-edit queued events are discarded before binding. Device-table compaction remaps retained Lock rule IDs without losing the other keypad's assignments.

Replaced file-only hardware template import/export with an editable multiline SKAC JSON field: load current, paste/edit, copy and Apply. Schema/chip/GPIO validation and original-revision conflict handling preserve invalid/unsaved drafts. The local private installer is served from `build/installer` at http://localhost:8080 while its local server is running; no public hosting or USB flash was performed.

Validation: full sanitizer suite 35/35 passed (56.88 s); after final additions, focused touch_store/local_http/access_settings tests pass 3/3 (0.32 s), including preservation of the remaining keypad's Lock assignment, removed-source export rejection, empty table decoding, and malformed/origin/auth/failure request paths. Synthetic browser checks pass for template parse/chip/revision errors, retained drafts, source-specific removal confirmation/cancel and mobile widths 320/390/1280. Intentional removal of the maintainer's real Touch was not performed. Full interrupted multi-store removal and real remove/reassociate remain pending. Final ESP32/C3 builds pass without compiler warnings. Final images: esp32: 1317984 bytes, SHA256 `f9f035115e0c1ac12d842698faf37d99d92bb6b23997f7b4267e9614956f0015`; esp32c3: 1404048 bytes, SHA256 `69f6d84a266d0db0b6f751bd71182b1f9781e52630ddd632cd6ffa8dd4a9f630`. The installer bundle has been regenerated with these images. On the actual C3, supported OTA reaches VALID and serves the new template/removal UI; malformed/unknown removals and wrong-target templates return 400 without changing configuration or association. A repeated complete postboot configuration/Wi-Fi/association comparison passes. The first pre-update in-memory snapshot comparison failed without identifying which field differed; no snapshot was retained as a board backup. This initial discrepancy is tracked as V1-27, not claimed resolved by later passes.

## Integrated V1 access prototype — earlier checkpoint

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


## BBB interface and guided-device correction (2026-11-28)

The maintainer rejected the flat form page and missing network discovery as an unauthorized reduction of the BBB baseline. ADR-023 restores actual BBB navigation/status/cards/theme, automatic Wi-Fi scan/select/rescan, AP settings/control, saved-network clearing and captive-portal redirect. Local authentication remains optional/default off under System, with confirmation/reveal preserved. Touch setup is now account → named nearby account device (model/family and MAC visible) → actual progress/error → live credential test; no manual MAC entry or combined address/account form. No accepted V1 feature is removed.

Verified: all 26 host cases PASS (56.52 s, ASan/UBSan); new device-list cases cover named records, address parsing, malformed/empty/over-limit responses. HTTP cases cover scan success/empty/busy/error/configured-auth denial, AP redaction/confirmation and captive redirect. Exact-HTML isolated Chrome checks PASS BBB navigation/hidden unrelated tabs, auto scan/sort/dedup/selection, empty/busy recovery, safe SSID text, theme, optional-auth confirmation, account-password clearing, name + secondary MAC, explicit model confirmation, actual-status progress/test-before-finish, logout, all four tabs at mobile width and no uncaught JS error. Browser account/cloud/BLE responses are synthetic, not physical association proof.

Authorized C3 native lab PASS: BLE/web boot, real GCM roundtrip/bad-tag rejection, BLE scan start/completion and **Wi-Fi scan with 10 networks**. No SSIDs logged or backed up; no account request, pairing or GPIO call performed by that test. Both normal ESP32/C3 builds pass without warnings/errors and disable both lab options. The final normal C3 was flashed without settings erasure/backups; filtered serial boot confirms BLE/web ready with no lab execution or observed boot error. The Mac Wi-Fi/VPN was not changed. Current normal binaries: C3 1291376 bytes, SHA256 d242c9987898f2eb61be2ce10a43bdfff45a46cd1e847fec6ea5a7c81e676830; ESP32 1212256 bytes, SHA256 c1d1687fad24d7c92b1a6ca7bca9202eafad4d5a102f0973c02bf5094f76c033.

Still pending: real SwitchBot account/MFA/device payload, named Touch physical association/credential/reconnect, live STA handoff/recovery and subsequent local rule/relay integration. All earlier image hashes/status sections below are historical evidence, not current installation identifiers.


## Touch diagnostic increment (2026-11-28)

Independent `skac_touch` now implements bounded Touch runtime framing, actual library GCM prefix verification, supported method/raw-reference decoding, immediate diagnostic events and exact retry dedup. `touch_manager` adds native NimBLE discovery/GATT, a transient account/provisioning worker and versioned ordinary-NVS pairing records/generation. The local UI selects a discovered candidate, requires physical Touch/ownership confirmation and reports configuration sent pending real credential verification. Account data/keys/frames are not returned/logged. Local events do not depend on cloud/network calls; no GPIO provider is connected.

Actual evidence: both ESP32 and ESP32-C3 normal builds pass. All 22 host cases pass with ASan/UBSan; new cases use the real pinned external GCM known-answer self-tests and independently authored synthetic protocol/HTTP/cloud fixtures. Cloud transport is mocked, not real TLS/account evidence. On authorized C3 SuperMini: native BLE + web boot, real native GCM roundtrip and bad-tag cleanup, active scan start and completion all PASS. The opt-in lab BLE image makes no pairing/account/relay calls; normal image disables both lab options. Isolated Chrome tests of the exact embedded HTML pass optional-auth/confirmation/show controls, no horizontal mobile overflow, required Touch confirmation, clearing the transient password, preserving selection, saved Wi-Fi-password omission and BBB IP handoff. The fixture server is mocked, not radio/hardware UI proof.

Still unverified: real SwitchBot account endpoint compatibility/MFA, manufacturer provisioning acknowledgements, an identified authorized Touch's association/credential events/reconnect, real STA provisioning/recovery, offline local-access/relay behavior and ESP32 physical hardware. Do not call V1-B accepted until a real supported credential is repeatedly displayed. PR #10 remains deferred; PR #11's BBB AP/web CI passed and was merged preserving history. No public release/distribution or production deployment.

The following earlier records preserve chronology and scoped evidence; current implementation above and ADR-021/022 govern.


## Optional authentication correction (2026-11-28)

The first V1-A upload incorrectly required account creation and lacked confirmation/reveal controls. The maintainer rejected that unrequested deviation from BBB and reported inability to log in. ADR-021 supersedes all mandatory-auth/first-use STA gating in the initial record below. This was not an accepted product requirement.

Current source/normal image: optional HTTP authentication off by default, Wi-Fi usable without an account, GET/POST /api/auth/config settings, password+confirmation and show/hide controls. Mismatches reject before saving on both frontend and firmware. Disabled hidden auth fields cannot block saving after a mismatch; enable/login/disable works without factory reset. The Basic challenge declares UTF-8. No advanced owner/session/worker/TLS requirement is added.

Actual evidence: 14/14 host cases passed after the optional-auth change; four changed HTTP/BBB-auth cases passed again after final request-validation edits. A real isolated Chrome UI test checked default-off state, visible Wi-Fi, matching-field requirement, mismatch causing zero requests, show/hide for both fields, disable-after-mismatch and a 390px layout with no horizontal overflow. Its backend is explicitly synthetic; these are frontend tests, not radio provisioning proof. The integrated automation runtime was unavailable; a separate temporary headless profile was used and closed without touching the maintainer's browser/network.

An isolated developer image tested actual HTTP over loopback, real native Basic decoding/SHA256/NVS and two software reboots on the SuperMini. All functional checks passed: anonymous access with auth off, mismatched confirmation rejected without enabling auth, explicit enable, anonymous denial while enabled, correct UTF-8 login, enabled state/login after reboot, explicit disable, anonymous access restored, disabled state/access after reboot. The public synthetic test account was then removed. An earlier run was disrupted by opening a serial monitor/reset during the test; its state-marker failure was not valid product-persistence evidence. The controlled run flashed without auto-start, used one reset and kept serial open; both intentional reboot stages reported software reset and passed.

Normal firmware excludes main/lab_http_test.c (SKAC_DEVICE_HTTP_TEST=OFF) and was installed after regression, with no test account. The lab image uses a separate SKAC_BUILD_ROOT and is never a distribution artifact. Source/build identity and final sizes are recorded in the follow-up validation record; no board backups, eFuse or Mac Wi-Fi/VPN changes. Ordinary HTTP trust limitations remain explicit. Touch integration is the next product priority, not more auth infrastructure.

## BBB AP/web increment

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

Checkpoint capacity follow-through: actual C3 creation of 64 disabled synthetic credential mappings, 32 disabled shared MQTT actions and one configured-keypad Lock rule (65 rules) passes, including overflow/dependency rejection and complete cleanup. No output activation or publication and no device backup. Populated sample free/largest/minimum heap 52384/40960/18368 bytes; profile 8221 bytes. This tests counts with one Touch, not four-device concurrency, maximum-length fields, TLS/provisioning overlap or physical authorization.
