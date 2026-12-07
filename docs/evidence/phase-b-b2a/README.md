# Phase B increment B2a — evidence (2026-12-05)

**Scope:** compact in-memory rule record only. No functional change, no new field, no SKAP v6. B2b and later increments are not authorized. Design: [PHASE_B_DESIGN.md](../../PHASE_B_DESIGN.md) ("Compact in-memory rule record").

**Baseline:** tag `phase-b-b1` (`f7d916b`), ELFs `8b946833e12f` (ESP32) and `6ee8ab5d3c8f` (C3).

| Commit | Change |
| --- | --- |
| `3afef51` | Golden SKAP digests recorded from the B1 encoder (`tests/host/test_rule_golden.c`), before any layout change |
| `47d0be5` | Design consolidated after the independent review: 48 B, priority and full generation kept |
| `5da9d20` | **B2a** `skac_rule_t` reordered, `event_kind` stored as `uint8_t`: 56 → 48 B |
| `7431ad8` | `s0-scenario.py saves` probe |

**B2a images:** `0a425c061df1` (ESP32) and `605f7d362408` (C3).

## Review observations checked against the code

| Observation | Finding |
| --- | --- |
| Priority cannot be dropped | Confirmed. The decoder reads it, the native validator accepts any value, the writer preserves it and `skac_access_evaluate` orders by priority, then ID (`test_access.c`). Kept as `uint16_t` |
| 40 B needs compromises | Confirmed. With priority and a 64-bit generation, 40 B needs a credential/Lock union plus bit-packed kind, enabled and count. The natural layout is 48 B |
| Generation width | The wire is already 32-bit (writer and native validator reject larger values), but the generic core binds 64-bit generations. Kept at 64 bits in memory |
| Raw struct persistence | None: SKAP is encoded field by field, so the layout is not a wire format |
| Save-path selection depends on `sizeof(access_settings_t)` | Confirmed (`access_manager.c`, dense candidate if the largest free block ≥ size). Measured below |
| Two-snapshot peak with v6 | Not applicable to B2a: encoded bytes are identical, so snapshot allocations are unchanged |

## Software verification

- **Host suite 78/78**, including `rule_golden`. Its two profiles have identical digests and byte-identical decode → re-encode round trips with the B1 encoder and the B2a layout:
  - the maximum profile (v2, 22,573 B);
  - a varied profile (v5, 21,781 B): mixed nonzero priorities, disabled rules, 1–4 actions, a Lock rule at generation `UINT32_MAX`, JSON-escaped MQTT.
- The rule wire section is the same in every SKAP version, so v2 and v5 cover it. v4 (HTTP details) keeps its own tests in `test_http_persistence`.
- **Local CI core PASS at `7431ad8`:** host, packaging, UI lifecycle, ESP32/C3 candidates and private installer. No GitHub Actions minutes used.

## Static (map files, [static-sizes.json](static-sizes.json))

| | ESP32 | C3 |
| --- | ---: | ---: |
| `sizeof(skac_rule_t)` | 56 → 48 B | 56 → 48 B |
| `sizeof(access_settings_t)` (dense edit/restore candidate) | 26,608 → 25,552 B | 17,392 → 16,848 B |
| DRAM (.data + .bss) | **−1,056 B** (predicted −1,056) | **−544 B** (predicted −544) |
| Flash code | +76 B | −20 B |
| Application image | +80 B | −32 B |

- **Cumulative against the ADR-040 closure (`af36917`):** −1,824 B ESP32 and −1,312 B C3.
- **Stack frames:** every function frame is unchanged on both targets, except `enqueue_http` on the ESP32 (128 → 144 B, register allocation).
- No stack size was changed.

## Bench

**Profile preservation across OTA:** both real profiles verified before and after the application-only OTA B1 → B2a.
- The C3 real profile has no rules.
- Full-capacity rule decoding was therefore exercised by the populated runs: 12 reboots (ESP32) and 18 (C3) alternate B1 and B2a reading the same NVS banks.
- Every run decoded the 128+1 / 64 rules. Configurations were restored and verified afterwards.

### Realistic profile, balanced A/B ([ab-b1-vs-b2a.json](ab-b1-vs-b2a.json))

Order A,N,N,A,A,N,N,A on each board (A = B2a, N = B1). Same profile and workload as the B1 verification.

**Identical work per run:** events, HTTPS 10/10 with 0 dropped, MQTT, the single save refused by the TLS gate and accepted on retry, and no allocation failure on the local path.

| | ESP32 B1 | ESP32 B2a | C3 B1 | C3 B2a |
| --- | --- | --- | --- | --- |
| Idle free heap after boot (median) | 47,254 | **48,388 (+1,134)** | 48,930 | **49,358 (+428)** |
| Idle largest block | 45,056 | 47,104 | 38,912 | 38,912–40,960 |
| Minimum free heap since boot | 4,552 / 7,824 / 10,868 / 9,132 | 10,528 / 6,912 / 12,168 / 11,908 | 9,240 / 4,760 / 10,672 / 1,052 | 880 / 4,204 / 2,340 / 12,744 |
| Lowest sampled largest block | 9,216 – 16,384 | 12,800 – 18,432 | 7,680 – 7,936 | 7,680 – 9,216 |
| Allocation failures (local) | 0 (0) | 0 (0) | 1 wifi in one run (0) | 0 (0) |

- **Permutation tests on medians, B2a against B1:**
  - idle free heap: p = 0.06 on both boards (the four runs per image do not overlap);
  - minimum heap: p = 0.31 (ESP32) and 0.63 (C3);
  - lowest largest block: p = 0.49 and 0.43.
- **C3 minima of about 1 KB occur with both images**: this is residual R1.

### Save paths under load ([saves-probe.json](saves-probe.json))

**Method:** 20 saves per run on the full profile. Each save is attempted as soon as an HTTPS Manual Test starts and retried every 0.5 s, so it lands right after the TLS session releases the gate.

**Results:**
- 280 saves (ESP32 4 runs, C3 10 runs): **all accepted, revision advanced, no `storage_error`, no new allocation failure**, on both images.
- Configurations restored and verified after each series.

**Path:**
- All saves took the dense candidate path. The lowest largest block at save time was 27,648 B on the ESP32 and 21,504 B on the C3, above both images' candidate sizes.
- The snapshot path was not reached with a full profile on the bench.
- It runs for small profiles (stored size < half the candidate): it is used by every `prepare`/`restore` edit on the real profiles, which verified correctly.
- Its allocation-failure handling is host-tested (`access_snapshot`, `settings_transaction`).
- B2a leaves the snapshot bytes and their allocations identical.

**C3 minimum free heap during the save series** (since boot, 5 runs each):

| | Runs |
| --- | --- |
| B1 | 18,476 / 18,640 / 18,524 / 11,628 / 18,564 (median 18,524) |
| B2a | 11,292 / 8,988 / 8,668 / 19,796 / 10,396 (median 10,396) |

- Permutation test p = 0.12, so not significant. Four of the five B2a runs are nonetheless the four lowest values.
- The ESP32 shows no such pattern: B1 13,600 / 13,760, B2a 16,648 / 15,892.
- Heap sampled at each save is equal (C3 median free 45.9–46.6 KB on both images).

### Targeted check: where the C3 minimum falls ([saves-timeline.json](saves-timeline.json))

Authorized by the maintainer after the series above; no firmware change (probe `c1bc037`, `S0_SAMPLE=1`).

**Method:**
- 8 C3 runs, order A,N,N,A,A,N,N,A, each after an application-only OTA reboot and 90 s idle.
- Same 20-save cycle, plus a status sample every second in the 3 s after each save.
- Every sample is kept with its phase: start, TLS window (Manual Test running, save refused) or after the save.

**Results:**
- 160/160 saves accepted on the dense path, no new allocation failure, configuration restored and verified.
- Minimum since boot at the first sample: 36.5–38.5 KB with both images, so boot is not where the minimum falls.
- **Every fall of the minimum, in all 8 runs, was in a TLS window.**
  - None was in the 1 Hz samples after a save, which cover the save's candidate allocation and commit.
- The two deepest falls were single drops of about 10–12 KB, between the 0.5 s and 1 s samples of one TLS window:
  - B2a 22,604 → 12,260 B (run 1, save 3);
  - B1 20,596 → **8,912 B** (run 3, save 8).

| C3 minimum free heap since boot | B1 | B2a |
| --- | --- | --- |
| This check, 4 runs each | 16,660 / 8,912 / 18,616 / 19,060 (median 17,638) | 12,260 / 16,136 / 19,240 / 19,324 (median 17,688) |
| Both series, 9 runs each | median 18,524 | median 12,260 |

- This check: p = 0.89.
- Both series combined: p = 0.29.

**Reading:**
- The low tail is a transient of the HTTPS (TLS) session. It reached 8.9 KB with B1, the lowest value of the check.
- The save path did not set the minimum in any sampled run.
- The B2a tendency of the first series did not reproduce.
- This is the C3 TLS residual R1, not a B2a effect.

## Assessment

**Verified:**
- 56 → 48 B rule record with unchanged SKAP bytes, semantics, priority ordering and capacities.
- Static savings exactly as predicted: −1,056 B (ESP32) and −544 B (C3).
- Higher idle heap on both boards.
- No regression of the realistic profile.
- 440/440 saves accepted under load (280 in the first series, 160 in the targeted check).
- Profiles preserved across OTA in both directions.

**Open point of the first save series, checked:**
- The lower C3 minimum with B2a (median 10.4 KB against 18.5 KB, p = 0.12) did not reproduce in the targeted check (p = 0.89; combined p = 0.29).
- Every fall of the minimum lies in a TLS window, with both images (B1 down to 8.9 KB), never after a save.
- It stays recorded under R1 (C3 TLS transients). It is not attributed to B2a.

**Not verified:**
- The fragmented snapshot path with a full profile on hardware: the bench never fragmented enough to reach it.
- C3 keypad events (R5).

**Bench state:** both boards run B2a from `ota_1` (`running_offset` 2162688), with original configurations restored and verified. Rollback to B1 is an application-only OTA of `/private/tmp/skac-b1/...` or a build of tag `phase-b-b1`.

**Maintainer decision (2026-12-05):** B2a accepted on this evidence. Checkpoint tag `phase-b-b2a`. Both boards stay on the B2a images with preserved configurations. The open residuals (R1 including the C3 TLS-window drops, R2, R3, R5, the fragmented snapshot path on hardware) remain open and are not declared resolved. No stack is resized and B2b is not authorized.
