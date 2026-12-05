# Phase B increment B1 — evidence (2026-12-05)

**Scope:** B1 only ([ADR-041](../../DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract)). B2 and later increments are not authorized.

**Baseline:** tag `phase-b-baseline-pre-b1` at `850f144`. The firmware is identical to the stabilization closure (`af36917`); its bench ELFs are `c257dd6c6616` (ESP32) and `22298d58dbe0` (C3).

**Changes, one commit each:**

| Commit | Change | Purpose |
| --- | --- | --- |
| `6fe573f` | **B1.1** Caller-sized plan and report buffers | Native path uses 4 entries, Manual Test 1 (no heap), generic core 128. Overflow denies the whole plan before any effect |
| `7b0a1c0` | **B1.2** Observation cache stores `access_observed_t` | 64 → 40 B per entry |
| `d706f04` | **B1.3** HTTP start deadline 10 s, rechecked after the TLS gate wait | Fixes R4 |

**B1 images:** `8b946833e12f` (ESP32) and `6ee8ab5d3c8f` (C3), installed by application-only OTA.

**Software verification:**
- Host suite 77/77 at every step.
- New tests: evaluator and executor capacity contract, a Manual Test that aborts on any `calloc`, and eight TLS-gate deadline scenarios in `test_http_worker`.
- Private CI run `47505313760`: 9/9 jobs passed.

## Method

- Both boards were filled to full capacity: ESP32 128 credentials and 32 actions; C3 64 credentials and 32 actions.
- All services active: Wi-Fi, BLE, MQTT on 1883, HTTPS to `ntfy.roblab.uk/v1/health`, and web reads, saves and SSE (`scripts/s0-scenario.py populate|prepare`).
- Each image was installed by OTA. After a 60 s idle boot sample, the realistic profile ran: 100 events 18 s apart, plus 10 min idle.
- Then the `pairs` probe ran: 10 × two back-to-back HTTPS Manual Tests.
- The ESP32 ran without synthetic pulses (real relay). The C3 ran synthetic pulse and MQTT Manual Tests every 5 events, matching the baseline `c3-mqtt-46min.json`.
- Configurations were restored and verified after each phase.
- There were no keypad events in any run.

## Results

### Static (calculated from map files, [static-sizes.json](static-sizes.json))

| | ESP32 | C3 |
| --- | ---: | ---: |
| DRAM (.data + .bss) | **−768 B** | **−768 B** |
| Flash code | −392 B | −76 B |
| Application image | −384 B | −64 B |

- B1.1 changes no static RAM: the old plan lived on the stack or the heap.
- The whole DRAM delta comes from B1.2.

### Stack (function frame sizes from the ELF)

| Path | ESP32 baseline → B1 | C3 baseline → B1 |
| --- | --- | --- |
| `local-access` worker + event processing | 3,728 → 656 B | 3,744 → 672 B |
| Manual Test handler (httpd) | 880 → 448 B | 912 → 464 B |
| HTTP worker | 528 → 528 B | 544 → 560 B |

Measured watermarks:
- **Without keypad events,** `local-access` unused falls from 5,512 to 5,016 B on the ESP32. Event processing is now inlined into the worker loop, so its 656 B frame is always reserved.
- **With real keypad events** ([esp32-stack-keypad.json](esp32-stack-keypad.json)), three presses per image at full capacity, each running a 500 ms relay pulse, a synthetic MQTT publish and an HTTPS GET: `local-access` unused **1,888 B (baseline) → 4,968 B (B1)**, +3,080 B, matching the 4,970 B calculation. HTTP 3/3 responses, MQTT 3/3, no allocation failures on either image. Other task watermarks are unchanged within ±100 B.
- No stack size was changed.

### Heap

| | ESP32 baseline | ESP32 B1 | C3 baseline | C3 B1 |
| --- | ---: | ---: | ---: | ---: |
| Boot idle free (60 s) | 46,552 | 47,352 | 48,104 | 48,972 |
| Boot idle largest block | 45,056 | 45,056 | 36,864 | 38,912 |
| Manual Test plan allocation | 2,608 per test | 0 | 2,608 per test | 0 |

### Behavior under load (realistic profile, 46 min)

| | ESP32 baseline | ESP32 B1 | C3 baseline (`c3-mqtt-46min`) | C3 B1 |
| --- | ---: | ---: | ---: | ---: |
| HTTPS responses / dropped | 100 / 0 | 100 / 0 | 100 / 0 | 100 / 0 |
| Request failures (excluding retried saves) | 0 | 0 | 0 | 0 |
| Allocation failures (local path) | 0 (0) | 0 (0) | 7 wifi (0) | 2 wifi (0) |
| Minimum free heap since boot | 11,516 | 7,220 | 3,200 | 632 |
| Lowest sampled largest block | 28,672 | 22,528 | 14,848 | 14,336 |
| Idle largest block after the run | 36,864 | 22,528 | 16,384 | 14,336 |
| Idle free after the run | 46,336 | 47,148 | 47,624 | 48,624 |

**R4 probe, 20 HTTPS requests in back-to-back pairs:**

| | Responses | Dropped |
| --- | ---: | ---: |
| Baseline, both boards | 10 | 10 (every second request) |
| B1, both boards | 20 | 0 |

**C3 short A/B** ([c3-ab-short-runs.txt](c3-ab-short-runs.txt)): three alternating cycles, each of 10 events after a reboot, same configuration.

| | Minimum free heap | Lowest sampled largest block |
| --- | --- | --- |
| Baseline | 3,540 / 7,464 / 7,552 | 21,504 / 20,480 / 20,480 |
| B1 | 6,352 / 12,112 / 5,332 | 11,264 / 18,432 / 10,752 |

### Targeted verification of the heap observation

Data: [ab-verification.json](ab-verification.json), produced by `scripts/ab-heap.py`.
- Each run: application-only OTA of a prebuilt image, 90 s boot, then 10 realistic-profile events (18 s period, 30 s idle) with a 1 Hz heap sampler.
- Same populated configuration and the same order-balanced sequence for all images.
- **Work is identical across images**, not only the request count: per run, the same events, HTTPS responses, MQTT submissions, refused-and-retried reads (60) and SSE bytes (780 ESP32, 1,247 C3). One C3 baseline run had 9 instead of 10 responses.
- Bisection images: B1.1 and B1.2 ELFs rebuilt from their commits, converted with `esptool elf2image` (method checked by reproducing the B1.3 image byte for byte).

**ESP32, all 20 runs pooled (B baseline, P1 B1.1, P2 B1.2, N B1):**

| | Runs | Minimum free heap since boot | Lowest sampled largest block | Lowest sampled free |
| --- | ---: | --- | --- | --- |
| Baseline | 7 | 7,048 – 10,924 (median 10,180) | 13,312 – 16,384 (median 16,384) | median 17,580 |
| B1.1 | 3 | 6,528 – 9,832 | 11,776 – 15,360 | |
| B1.2 | 3 | 7,940 – 10,928 | 11,264 – 14,848 | |
| B1 | 7 | 3,732 – 11,012 (median 9,700) | 9,216 – 17,408 (median 14,848) | median 17,812 |

- Exact two-sided permutation test, baseline against B1 medians: minimum heap p = 0.49, largest block p = 0.27, lowest free p = 1.0.
- In the first balanced series the baseline happened to stay at 10.2–10.9 KB. In the bisection the same baseline image fell to 7,048 and 7,904 B, and B1 stayed at 7,512–9,924 B.
- B1.1 and B1.2 fall inside the same range, so no commit can be singled out.
- The only value outside the baseline range is one B1 run (3,732 B, largest block 9,216 B at the second iteration: concurrent TLS session, reads and save). It did not recur in 6 further B1 runs.

**C3, 8 balanced runs:** baseline minimum 236 / 6,344 / 7,640 / 6,600, B1 8,960 / 5,316 / 10,560 / 8,192. Lowest largest block 7,680–10,752 against 7,680–9,216. No regression.

**Conclusion:** the earlier lower minima are not reproducible with comparable work. They are run-to-run variance of heap layout under concurrent TLS, web and save activity (residual R1 class), not a B1 effect. The B1.3 timing change (worker waits for the gate) did not measurably change overlap peaks.

## Assessment

**Verified:**
- −768 B static RAM on both targets.
- No Manual Test heap allocation.
- Smaller Manual Test and event-path frames (calculated from code; event path not yet measured, see below).
- +0.8 KB boot-idle free heap.
- R4 fixed on both boards (20/20 instead of 10/20).
- No functional regression in the realistic profile: HTTPS 100/100, MQTT up, no request failure, no local-path allocation failure.
- Configurations restored and verified.

**Open observation (superseded by the targeted verification above):**
- **Minimum heap.** In the long runs, the minimum free heap and the largest free block under load were lower with B1 on both boards.
- **C3 short A/B.** The minimum heap overlaps between the two images. The lowest sampled largest block was lower with B1 in 3 of 3 cycles.
- **Attribution.**
  - B1 adds no allocation and removes one, so no mechanism attributable to B1 is known.
  - Single-run minima are known to vary widely (residual R1: the same baseline image measured 3,200 to 7,552 B on the C3).
  - The evidence is nevertheless insufficient to state that fragmentation under load is unchanged.

**Verified after the targeted verification:** the `local-access` stack gain with real keypad events (+3,080 B unused on the ESP32), and no reproducible heap regression.

**Not verified:** C3 keypad events (residual R5). Memory residuals R1–R3 are unchanged by B1.

**Maintainer decision (2026-12-05):** B1 accepted on this evidence. Checkpoint tag `phase-b-b1`. Both boards run the B1 images with preserved configurations. No stack is resized and B2 is not authorized.
