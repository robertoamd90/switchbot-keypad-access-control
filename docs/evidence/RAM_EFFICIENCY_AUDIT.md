# RAM efficiency audit

Follow-up resource work is governed by [ADR-040](../DECISIONS.md#adr-040--deterministic-resource-model-and-stabilization-before-phase-b) and the [resource stabilization plan](../RESOURCE_PLAN.md).

Source baseline `79e2ef7` on `feat/touch-beta`, layout `4m-dev-v2`. Byte counts below are requested storage, excluding allocator metadata. Native type sizes come from the DWARF `DW_AT_byte_size` in the matching ESP32 and ESP32-C3 `skac.elf` files. This is a source and binary audit. It supplies no new device heap, fragmentation or timing measurements. See [earlier stability measurements](FIRMWARE_STABILITY.md) and [association progress measurements](TOUCH_STABILITY_INVESTIGATION.md) for the conditions of previous tests.

## 1. Store each diagnostic message once

**Implemented in `1bcd728`. The two linked ELFs each confirm a 7,680 B reduction in static DRAM.** The previous ring stored a 160-byte copy of the immutable message in each of 48 records. Each new record stores only the code, sequence and monotonic timestamp. The reader copies those fields into the caller's batch under the lock and fills in the existing text fields after unlocking. The public record, cursor, retention, eight-line batch and SSE consumer remain the same.

| Target | Ring before → after | Total `.dram0.bss` before → after |
| --- | ---: | ---: |
| ESP32 | 8,832 → 1,152 B | 69,960 → 62,280 B |
| ESP32-C3 | 8,832 → 1,152 B | 58,760 → 51,080 B |

These are ELF symbol and section sizes from `79e2ef7` and `1bcd728`, built with the pinned ESP-IDF v6.0.3 and `4m-dev-v2` layout. The `.dram0.data` section measured the same before and after on each target. The host regression verifies exact text and zero padding for every diagnostic code, sequence and timestamps across wraparound, cursor gaps, and reads while four producers emit. Device heap and native SSE runtime were outside this measurement.

## 2. Remove redundant MQTT strings from the publication queue

**Implemented in `8283096`. The two linked ELFs each confirm a 2,560 B saving in queue storage for the lifetime of the queue.** Each entry keeps the action reference, event ID, original reception time and configuration revision.

The worker resolves the topic and payload after acquiring the existing edit gate without waiting. It checks the active configuration revision, reference bounds and action eligibility before borrowing the strings. The edit gate keeps that storage valid until the synchronous MQTT call returns. The local event mutex is available throughout MQTT I/O. The worker's early check and the publisher's final check still enforce freshness and connectivity. Host tests exercise a competing edit during publishing, deletion and reordering after enqueue, invalid references, expiration and broker or Wi-Fi unavailability.

| Target | Entry before → after | 16-slot storage before → after |
| --- | ---: | ---: |
| ESP32 | 200 → 40 B | 3,200 → 640 B |
| ESP32-C3 | 200 → 40 B | 3,200 → 640 B |

The entry sizes are the DWARF sizes of `publication_t` from `ad6f80c` and `8283096`, built with the pinned ESP-IDF v6.0.3 and `4m-dev-v2` layout. FreeRTOS allocates the queue control structure plus 16 times the entry size. The calculation excludes the unchanged control structure and allocator overhead. The worker stack allocation is unchanged. Together with the console, the measured reduction is **10,240 B per chip** when the MQTT queue exists. Runtime heap and broker behavior on physical hardware were outside this measurement.

## 3. Reduce the cost of reading access history

**Implemented literal keys. The eight-event fixture saves 1,646 B and 164 allocations per response.** The keypad detail and history pages request history during visible refreshes. The native handler snapshots up to eight records under its lock, then creates the page after unlocking. cJSON references literal field names and owns the string values, including the labels and action summaries from the snapshot. The handler frees the record page before printing the response. See `components/access_history/access_history_native.c` and `components/web_manager/web_manager.c`.

| Original synthetic page | Target JSON tree before → after | Host peak before → after | Host allocations before → after | Wire bytes |
| --- | ---: | ---: | ---: | ---: |
| Empty | 774 → 640 B | 3,014 → 2,880 B | 31 → 19 | 207 |
| One credential event | 1,914 → 1,591 B | 4,682 → 4,359 B | 80 → 49 | 559 |
| Eight credential events | 9,894 → 8,248 B | 21,735 → 20,089 B | 411 → 247 | 3,030 |

The host comparison compiled both versions of the production builder against the same pinned cJSON. Allocation hooks counted the snapshot, JSON tree and print buffer through `cJSON_PrintUnformatted`, excluding allocator overhead. Printed responses matched byte-for-byte in all three fixtures. The peak values are host measurements. The target tree column uses the 40 B node size from the two ELFs.

## 4. Export keypad backup metadata directly

**Implemented direct export. The complete synthetic settings response saves 986 B with an empty fixture and 16,027 B with a populated fixture, including the new snapshot.** The Touch exporter captures names, MAC addresses and generations for up to four paired devices under the existing mutex. It builds the reference-only JSON section after unlocking. Stored order, field values and defaults match the previous backup. The snapshot contains only the fields needed by that section.

| Fixture | Metadata stage heap before → after | Complete response peak before → after, with snapshot | Net reduction |
| --- | ---: | ---: | ---: |
| No paired devices, candidates or events | 3,311 → 366 B | 5,920 → 4,934 B | 986 B |
| Four paired devices, eight candidates, 12 recent events | 21,932 → 2,332 B | 24,541 → 8,514 B | 16,027 B |

The host harness ran the before and after production exporters with the original Touch fixtures and identical synthetic Wi-Fi, AP, MQTT, authentication and access metadata. It measured requested heap bytes through the final cJSON print and added the 304 B snapshot while the new exporter was active. The new whole-response peak occurred during printing, after the snapshot's lifetime. Even charging the entire snapshot against the metadata stage, that stage saves 2,641 B in the empty fixture and 19,296 B in the populated fixture. These conservative figures exclude the old diagnostic exporter's stack usage and allocator metadata. Both complete backups were byte-for-byte identical. The measurements describe host fixture behavior.

## 5. Reduce small allocations for live output updates

**Implemented literal keys. The two-output fixture saves 270 B and 27 allocations per snapshot. The eight-output fixture saves 912 B and 87 allocations.** The serializer references literal field names in the envelope and rows. cJSON still owns the dynamic output names and formatted boot ID. The SSE worker uses the same captured state, unchanged-state comparison and frame writer.

| Original fixture | Target JSON tree before → after | Host peak before → after | Host allocations before → after | JSON bytes |
| --- | ---: | ---: | ---: | ---: |
| Two driven outputs | 1,505 → 1,235 B | 3,229 → 2,959 B | 63 → 36 | 485 |
| Eight driven outputs | 4,841 → 3,929 B | 10,839 → 9,927 B | 197 → 110 | 1,589 |

The host harness ran both production serializers with the pinned cJSON and counted requested heap bytes through the final unformatted print. It passed each payload to the production SSE writer with a synthetic HTTP sink. Both resulting `outputs` frames matched byte for byte. The target tree column uses the 40 B node size from the two ELFs. The host peaks exclude allocator overhead and concurrent tasks.

### Measurement method

The synthetic fixtures ran the production history, output and Touch builders with the build's cJSON 1.7.19. For each completed tree, count 40 B per node (both target ELFs), plus the lengths including terminators of owned keys and string values. Print the actual tree unformatted to obtain wire length. Tree plus wire plus one is a **lower bound** during printing. Allocator overhead, growth slack, HTTP buffers, TLS and scheduler interleavings are excluded.

The history fixture uses retention 32, all three choices available, one known action per event, label `Example` and action text `Entrance relay`. IDs, references and sequences run from 1 to 8. The output fixture uses names `Output 1` through `Output 8`, driven idle outputs and uptime 60,000 ms. The backup uses the empty and populated fixtures in `tests/host/test_touch_progress.py`. These figures describe reproducible allocation shapes rather than physical board high-water marks.

### Other contiguous allocations and boundaries

| Path | Current requirement on ESP32 / ESP32-C3 | Disposition |
| --- | --- | --- |
| Compact access backup validation and restore, `access_manager.c:1254–1296` | 26,608 / 17,392 B contiguous private candidate | Known deliberate isolation of the live profile. Keep it. Ordinary edits already have the small-block fallback at lines 1476–1503. |
| History retention change, `access_history_native.c:210–226` | A second ring of 7,440, 14,864 or 29,712 B on either target while the old ring remains live | Resolved by ADR-039: there is no RAM ring, so retention changes allocate nothing. |
| History startup failure, `access_history_native.c:153–191` | Ring removed by ADR-039. Previously: if worker creation fails with default retention, the 7,440 B ring and 1,856 B queue payload remain allocated, plus queue control and mutexes | Low-complexity cleanup with zero healthy-boot savings. Release only initialized resources on failure and clear handles. Main logs the failure and continues. The allocated resources then remain for that boot. |
| Configuration JSON request body, `web_manager.c:586–594` | Above the 512 B stack buffer, requests may allocate up to 40,960 / 8,192 B contiguous while cJSON parses | Existing chip-specific limits and compact backup alternative. Keep the bounds. Legacy embedded device restore also deep-copies its access subtree at `device_backup.c:228`. A borrowed reference with verified ownership could avoid that copy. |

Compare the same build layout and workload on each chip using the linker map, idle free 8-bit heap and largest block. For history and SSE, record the minima *during* a populated page read with a live output viewer, and confirm recovery after the response. Do not sum unrelated request peaks. The previously observed 660 B Relay low-water mark motivates measuring headroom. Its cause was undetermined. No task-stack reduction, SDK radio tuning, capacity cut or protocol change follows from this audit.

## Device measurements on 2026-12-01

Both boards accepted the OTA and booted the firmware source at `19fe1b6` into slot `0x210000`, state VALID. The running ELF SHA-256 matched the uploaded image descriptor and local ELF on each board. The Relay AC X2 reported `fb5fc42cd86a24ad24676b563ed3cf95fa7fc5eb93410d7b2a9d76e23bea3472` and the SuperMini reported `42133728481a4c773ffb272641d7c49455c31ce97159a6a951688f8f4a687207`. The SuperMini prior-firmware rows below were measured before its OTA on `79e2ef7` in slot `0x40000`, with digest `e172181d62ad2d33500e06a0eb1c356bdd82ed1c2950eb42504b11f887c9a9d1`.

Both returned to their LAN addresses with saved Wi-Fi and one paired keypad. The Relay retained revision 94, five actions, one rule, two outputs and zero credential mappings. The SuperMini retained revision 287, six actions, one output and zero rules or credential mappings. Both summaries matched their pre-OTA state. Both reported healthy access storage and inactive commanded output states. These checks cover visible persisted settings and the presence of the pairing. Pairing keys and the complete settings were outside the readback.

### Heap and web workload

Each phase used 10 sampling rounds at one-second intervals. Idle used only `GET /api/access/status`. Concurrent reads used two HTTP connections with `GET /api/access/status` and `GET /api/access` in each round. The browser phase opened System → Diagnostics in one isolated Chrome tab and allowed normal page requests and one SSE viewer while sampling access status on a separate connection. The browser blocked write methods and the Wi-Fi scan route. No such requests were attempted. The boot minimum is the 8-bit heap low-water mark since restart, sampled at the end of each phase. Free heap and largest block are ranges over successful samples in bytes.

| Board and workload | Free heap | Largest free block | Boot minimum at end | HTTP successes |
| --- | ---: | ---: | ---: | ---: |
| Relay idle | 59,944–59,948 | 57,344 | 53,324 | 10/10 |
| Relay concurrent GETs | 53,440–59,224 | 47,104–57,344 | 42,984 | 20/20 |
| Relay Diagnostics tab | 49,356–53,380 | 47,104 | 36,576 | 10/10 |
| SuperMini idle, prior firmware | 50,308–50,504 | 23,552 | 4,124 | 10/10 |
| SuperMini concurrent GETs, prior firmware | 48,348–48,360 | 23,552 | 4,124 | 20/20 |
| SuperMini Diagnostics tab, prior firmware | 40,384–43,932 | 20,480–23,552 | 4,124 | 9/10 |
| SuperMini idle, after OTA | 61,336 | 51,200 | 54,236 | 10/10 |
| SuperMini concurrent GETs, after OTA | 57,964–60,956 | 38,912–51,200 | 45,284 | 20/20 |
| SuperMini Diagnostics tab, after OTA | 50,484–54,540 | 36,864–40,960 | 39,384 | 10/10 |

On the prior SuperMini firmware, one status connection closed during page startup (`RemoteDisconnected`). The next eight samples succeeded. All 40 requests succeeded after the OTA. The boot ID stayed constant within each run. After OTA, both boards displayed “Local access services ready” in the live Chrome console. A separate direct SSE read on each confirmed the `boot`, `outputs` and `log` events, then a keepalive. Diagnostics used existing messages. The exercise did not generate keypad events or actuate outputs.

### Comparison with earlier board measurements

- The closest documented single-GET comparison is [the Touch stability investigation](TOUCH_STABILITY_INVESTIGATION.md#physical-evidence). Its Relay at `d71c696` had 48,452 B free and a 40,960 B largest block. The current Relay idle median was **11,492 B higher**, with a largest block **16,384 B larger**. That is measured headroom under this workload. The earlier board had 553 seconds of uptime and prior BLE scans. The updated Relay was sampled at 41–96 seconds of uptime without a new scan or login. The boot minima of 832 B and 36,576 B therefore describe different workloads and elapsed times.
- The [earlier stability baseline](FIRMWARE_STABILITY.md#baseline-before-updates) measured the Relay at 50,332 B free and 31,744 B largest block, and the SuperMini at 51,116 B free and 20,480 B largest block. The SuperMini prior-firmware idle readings on `79e2ef7` were near that free-heap range. Its one-tab median of 43,932 B was also close to the roughly 43.4 KB documented at `124c46c` with [one UI client](../history/IMPLEMENTATION_LOG.md#previous-checkpoint--v1-31-configuration-memory-follow-up).
- On the same SuperMini with the same three workloads, median free heap increased **10,832 B idle**, **10,842 B with concurrent reads**, and **10,608 B with the Diagnostics tab**. The idle largest block increased from 23,552 to 51,200 B. The before run had about 57 minutes of uptime. The after run was sampled at 19–49 seconds of uptime. The before and after boot minima cover different histories.
- The ELF-derived **7,680 B static DRAM** and **2,560 B queue storage** reductions are independent of these point measurements. Both boards showed more headroom in the measured workloads. Differences in uptime, prior allocation activity and firmware prevent attributing the full change in free heap or largest block to these two edits alone.
