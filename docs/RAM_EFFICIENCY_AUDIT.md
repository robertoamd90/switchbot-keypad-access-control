# RAM efficiency audit

Source baseline `79e2ef7` on `feat/touch-beta`, layout `4m-dev-v2`. Byte counts below are requested storage, excluding allocator metadata. Native type sizes come from the DWARF `DW_AT_byte_size` in the matching ESP32 and ESP32-C3 `skac.elf` files. This is a source and binary audit. It supplies no new device heap, fragmentation or timing measurements. See [earlier stability measurements](FIRMWARE_STABILITY.md) and [association progress measurements](TOUCH_STABILITY_INVESTIGATION.md) for the conditions of previous tests.

## 1. Store each diagnostic message once

**Expected saving of 7,680 B of static DRAM on each chip, continuously. Complexity low, regression risk low.** Both linked ELFs place `s_lines` in `.dram0.bss` with size 8,832 B. The ring stores 48 records of 184 B. Every record holds a code **and** a 160-byte array containing the message selected by that code. All messages are immutable literals. The emit function accepts only the code and timestamp. See `components/skac_console/skac_console.c:22–26,47–86` and `components/skac_console/include/skac_console.h:10–12`.

Keep the code, sequence and monotonic time in each ring slot. Populate the caller's existing text field from the message table on read, after taking a consistent batch of metadata. Both target compilers size that internal record at 24 B, making the same 48-slot ring 1,152 B. The public read interface, messages, eight-line batch, sequence gaps and retention can all stay identical. Validate byte-for-byte output across wraparound and concurrent emit/read. Measure the resulting linker map and boot heap on each chip before claiming a particular increase in the largest free block.

## 2. Remove redundant MQTT strings from the publication queue

**Expected saving of 2,560 B for the lifetime of the queue on either chip. Complexity low to medium, regression risk medium.** This RAM would be available during ordinary BLE, HTTP and TLS activity, including when the queue is empty.

`main/app_main.c:70` starts the optional MQTT runtime. On successful initialization, `components/access_manager/access_manager.c:1012` creates 16 entries of 200 B each, irrespective of queue occupancy. Every entry already identifies the saved action, event, reception time and configuration revision. Enqueue also copies its 64-byte topic and 96-byte payload from settings (`access_manager.c:135`, `components/access_manager/include/access_settings.h:6`). Removing only those two leading arrays leaves 40 B per entry with the same alignment. Queue payload storage would fall from 3,200 to 640 B. Queue control and worker stack sizes stay the same.

Resolve the action reference against the matching revision inside the existing publication edit gate (`access_manager.c:165–200,904–928`). Check bounds, action type and revision before reading the strings. Keep the freshness and online checks at submission. Ensure the strings remain valid through the MQTT call without holding the local event mutex across I/O. If a copy is needed, copy one active publication on the worker side. Verify stale references after action deletion/reordering, MQTT loss and concurrent local GPIO processing. The previous optional-MQTT startup fix addressed failure isolation and already works independently of this storage opportunity.

Together, the first two changes would reduce live RAM by **10,240 B per chip** when the MQTT queue exists. The first is a linker allocation and the second is FreeRTOS queue storage. Neither changes a capacity. The projected 24 B and 40 B records were independently sized in scratch objects using the compilation flags from each build's `access_manager.c` command.

## 3. Reduce the cost of reading access history

**Expected saving of 1,646 B per full example page with literal JSON keys, or about 8 KB of row trees with a row-at-a-time response. Complexity and risk low for keys, medium for streaming.** The keypad detail and history pages request history during visible refreshes (`components/web_manager/index.html:1069–1092`). The handler copies up to eight records into a 1,856 B heap block, builds every event's JSON and then prints the entire document (`components/access_history/access_history_native.c:228–282`, `components/web_manager/web_manager.c:106,576`). The record block is freed **before** printing.

| Synthetic history page | Target JSON tree | Wire bytes | Tree plus minimum print buffer |
| --- | ---: | ---: | ---: |
| Empty | 774 B | 207 | 982 B |
| One credential event | 1,914 B | 559 | 2,474 B |
| Eight credential events | 9,894 B | 3,030 | 12,925 B |

For a small first patch, attach literal field names by constant reference using the existing cJSON API. On the eight-event page, 1,646 B across 164 individual key allocations are copies of literals. Keep ownership of event text and all error-path cleanup. If physical measurements still show pressure here, retain the bounded immutable record page and serialize one escaped row at a time after unlocking. Eight rows account for 9,120 B of tree storage, one for 1,140 B. This removes up to 7,980 B of simultaneous **row trees** in this fixture, before accounting for new chunk scratch. These alternatives overlap. Preserve page consistency under append/clear, filters, response fields and correct handling of a disconnected client.

## 4. Export keypad backup metadata directly

**Expected saving of remove a 2,039–13,702 B intermediate JSON tree in the measured fixtures, less any new metadata snapshot storage. Complexity low, regression risk low.** During `GET /api/settings/export`, `components/device_backup/device_backup.c:20–67,145–158` requests the complete Touch diagnostics tree and copies only pairing status, first paired name and five fields per keypad. The trees coexist until the source is deleted. This path remains active independently of the corrected association progress endpoint.

Use a bounded snapshot of the paired names, addresses and generations under the existing Touch mutex. Build the same reference-only section after unlocking. Retain the current formatting, order, model string and empty-device defaults. The old intermediate measured 2,039 B with no devices and 13,702 B with four paired devices, eight candidates and 12 events. The retained section measured just 206 B and 1,596 B respectively. These figures cover the metadata step. Whole-request peak also depends on the other sections and final print. No need to fetch account data or expose pairing material.

## 5. Reduce small allocations for live output updates

**Expected saving of 270 B per two-output snapshot, 912 B at eight outputs, using literal field names. Complexity low, regression risk low.** The SSE worker already skips unchanged state. Each initial or changed snapshot still builds the full output tree and prints it while the tree is live (`components/access_manager/access_view.c:11–51`, `components/web_manager/web_manager.c:318–335`). This can coincide with a history request handled by the HTTP task.

| Synthetic output state | Target JSON tree | Wire bytes | Owned key strings |
| --- | ---: | ---: | ---: |
| Two driven outputs | 1,505 B | 485 | 270 B |
| Eight driven outputs | 4,841 B | 1,589 | 912 B |

Use constant references only for literal keys. Dynamic names still need proper lifetime and JSON escaping. Keep the existing immutable sample, output comparison and SSE event framing. At two outputs the saving is modest. Prioritize this after the console, MQTT and history paths. A new task or permanent response buffer would add cost between events.

### Measurement method

The synthetic fixtures ran the production history, output and Touch builders with the build's cJSON 1.7.19. For each completed tree, count 40 B per node (both target ELFs), plus the lengths including terminators of owned keys and string values. Print the actual tree unformatted to obtain wire length. Tree plus wire plus one is a **lower bound** during printing. Allocator overhead, growth slack, HTTP buffers, TLS and scheduler interleavings are excluded.

The history fixture uses retention 32, all three choices available, one known action per event, label `Example` and action text `Entrance relay`. IDs, references and sequences run from 1 to 8. The output fixture uses names `Output 1` through `Output 8`, driven idle outputs and uptime 60,000 ms. The backup uses the empty and populated fixtures in `tests/host/test_touch_progress.py`, measuring the unprinted source of `add_touch_metadata`. These figures describe reproducible allocation shapes rather than physical board high-water marks.

### Other contiguous allocations and boundaries

| Path | Current requirement on ESP32 / ESP32-C3 | Disposition |
| --- | --- | --- |
| Compact access backup validation and restore, `access_manager.c:1254–1296` | 26,608 / 17,392 B contiguous private candidate | Known deliberate isolation of the live profile. Keep it. Ordinary edits already have the small-block fallback at lines 1476–1503. |
| History retention change, `access_history_native.c:210–226` | A second ring of 7,440, 14,864 or 29,712 B on either target while the old ring remains live | Administrative operation. The old ring preserves rollback on persistence failure. No reduction in retained records is warranted. |
| History startup failure, `access_history_native.c:153–191` | If worker creation fails with default retention, the 7,440 B ring and 1,856 B queue payload remain allocated, plus queue control and mutexes | Low-complexity cleanup with zero healthy-boot savings. Release only initialized resources on failure and clear handles. Main logs the failure and continues. The allocated resources then remain for that boot. |
| Configuration JSON request body, `web_manager.c:586–594` | Above the 512 B stack buffer, requests may allocate up to 40,960 / 8,192 B contiguous while cJSON parses | Existing chip-specific limits and compact backup alternative. Keep the bounds. Legacy embedded device restore also deep-copies its access subtree at `device_backup.c:228`. A borrowed reference with verified ownership could avoid that copy. |

Start with the console ring, then the MQTT queue. Compare the same build layout and workload on each chip using the linker map, idle free 8-bit heap and largest block. For history and SSE, record the minima *during* a populated page read with a live output viewer, and confirm recovery after the response. Do not sum unrelated request peaks. The previously observed 660 B Relay low-water mark motivates measuring headroom. Its cause was undetermined. No task-stack reduction, SDK radio tuning, capacity cut or protocol change follows from this audit.
