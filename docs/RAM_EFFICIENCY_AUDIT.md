# RAM efficiency audit

Source baseline `79e2ef7` on `feat/touch-beta`, layout `4m-dev-v2`. Byte counts below are requested storage, excluding allocator metadata. Native type sizes come from the DWARF `DW_AT_byte_size` in the matching ESP32 and ESP32-C3 `skac.elf` files. This is a source and binary audit. It supplies no new device heap, fragmentation or timing measurements. See [earlier stability measurements](FIRMWARE_STABILITY.md) and [association progress measurements](TOUCH_STABILITY_INVESTIGATION.md) for the conditions of previous tests.

## 1. Store each diagnostic message once

**Expected saving: 7,680 B of static DRAM on each chip, continuously. Complexity low, regression risk low.** Both linked ELFs place `s_lines` in `.dram0.bss` with size 8,832 B. The ring stores 48 records of 184 B. Every record holds a code **and** a 160-byte array containing the message selected by that code. All messages are immutable literals. The emit function accepts only the code and timestamp. See `components/skac_console/skac_console.c:22–26,47–86` and `components/skac_console/include/skac_console.h:10–12`.

Keep the code, sequence and monotonic time in each ring slot. Populate the caller's existing text field from the message table on read, after taking a consistent batch of metadata. Both target compilers size that internal record at 24 B, making the same 48-slot ring 1,152 B. The public read interface, messages, eight-line batch, sequence gaps and retention can all stay identical. Validate byte-for-byte output across wraparound and concurrent emit/read. Measure the resulting linker map and boot heap on each chip before claiming a particular increase in the largest free block.

## 2. Remove redundant MQTT strings from the publication queue

**Expected saving: 2,560 B for the lifetime of the queue on either chip. Complexity low to medium, regression risk medium.** This RAM would be available during ordinary BLE, HTTP and TLS activity, including when the queue is empty.

`main/app_main.c:70` starts the optional MQTT runtime. On successful initialization, `components/access_manager/access_manager.c:1012` creates 16 entries of 200 B each, irrespective of queue occupancy. Every entry already identifies the saved action, event, reception time and configuration revision. Enqueue also copies its 64-byte topic and 96-byte payload from settings (`access_manager.c:135`, `components/access_manager/include/access_settings.h:6`). Removing only those two leading arrays leaves 40 B per entry with the same alignment. Queue payload storage would fall from 3,200 to 640 B. Queue control and worker stack sizes stay the same.

Resolve the action reference against the matching revision inside the existing publication edit gate (`access_manager.c:165–200,904–928`). Check bounds, action type and revision before reading the strings. Keep the freshness and online checks at submission. Ensure the strings remain valid through the MQTT call without holding the local event mutex across I/O. If a copy is needed, copy one active publication on the worker side. Verify stale references after action deletion/reordering, MQTT loss and concurrent local GPIO processing. The previous optional-MQTT startup fix addressed failure isolation and already works independently of this storage opportunity.

Together, the first two changes would reduce live RAM by **10,240 B per chip** when the MQTT queue exists. The first is a linker allocation and the second is FreeRTOS queue storage. Neither changes a capacity. The projected 24 B and 40 B records were independently sized in scratch objects using the compilation flags from each build's `access_manager.c` command.
