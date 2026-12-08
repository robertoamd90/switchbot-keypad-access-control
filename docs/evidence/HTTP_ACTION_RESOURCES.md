# HTTP action resource measurements

## Phase A consolidation (`1dcdd2d` versus `1e9e800`)

The final Phase A consolidation replaces the experimental template parser with a unified five-variable substitution engine (`${event_id}`, `${credential}`, `${keypad}`, `${method}`, `${timestamp}`), backslash escaping, explicit Text/JSON escaping modes, dynamic HTTP custom header values, original UTC ingress timestamps, revision/generation-consistent metadata resolution, SKAP v5 and contextual UI help.

### Five-target firmware image sizes (pinned ESP-IDF v6.0.3 CI)

Application image sizes are padded `skac.bin` sizes from private CI runs (`47190624181` at `1e9e800` and `47197992592` at `1dcdd2d`) against the 1,900,544-byte (`0x1d0000`) OTA application slot.

| Target | `1e9e800` image | Consolidated image | Increase | OTA margin |
| --- | ---: | ---: | ---: | ---: |
| ESP32 | 1,362,128 B | 1,366,704 B | +4,576 B | 533,840 B (28.1%) |
| ESP32-C3 | 1,448,016 B | 1,452,736 B | +4,720 B | 447,808 B (23.6%) |
| ESP32-S3 | 1,354,864 B | 1,359,456 B | +4,592 B | 541,088 B (28.5%) |
| ESP32-C5 | 1,678,704 B | 1,683,520 B | +4,816 B | 217,024 B (11.4%) |
| ESP32-C6 | 1,674,464 B | 1,679,280 B | +4,816 B | 221,264 B (11.6%) |

### Static RAM, queues, stack and transient heap (32-bit C3 ABI)

Measured with `riscv32-esp-elf-gcc` (`-march=rv32imc_zicsr_zifencei -mabi=ilp32 -Os`):

- **Action and settings records (unchanged):** `access_action_info_t` remains **208 B**; `access_settings_t` remains **17,392 B** on C3 (64 credentials) and **26,608 B** on 128-credential targets. SKAP v5 reuses the existing action-option byte (0 extra persistence bytes).
- **Static RAM (`+320 B`):** `app.keypad_names[4]` stores four 80-byte `{id, generation, name[64]}` entries inside `access_manager`, avoiding cross-component lock dependencies with `touch_manager`.
- **Bounded queue memory (no full labels copied into queue entries):**
  - Local input queue (`input_t`, 32 entries): 24 B → 40 B (`+512 B`, 1,280 B total) for ingress UTC timestamp + validity.
  - Optional MQTT queue (`publication_t`, 16 entries, allocated only when MQTT enabled): 40 B → 72 B (`+512 B`, 1,152 B total).
  - Optional HTTP queue (`publication_t`, 8 entries, allocated only when an enabled HTTP action exists): 40 B → 72 B (`+256 B`, 576 B total).
- **Compiled stack frames (`access_expand.c`, C3 `rv32imc -Os`):** `access_expand_body` 64 B + `expand_slice` 176 B + `access_expand_format_timestamp` 112 B (352 B call chain); `access_expand_headers` adds `expand_headers_internal` 112 B (400 B call chain). Worker task stacks remain **6,144 B** (`http-actions`) and **4,096 B** (`mqtt-output`; 513 B stack payload buffer + 96 B metadata buffers during expansion, released before network publish).
- **Transient heap bounds (calculated):** During one active HTTP request, `http_worker` expands non-empty custom headers into up to **1,025 B** and non-empty bodies into up to **2,049 B** outside the access mutex and frees both after `access_http_send`. During configuration save/restore validation in JSON mode, `access_expand_validate_body` temporarily allocates a worst-case expansion buffer (up to 513 B for MQTT or 2,049 B for HTTP) plus a transient cJSON parse tree and frees both before returning.
- **Pending hardware acceptance:** Integrated heap/stack high-water marks and live runtime timings with BLE, Wi-Fi, MQTT over TLS, dynamic HTTP header/body expansion and concurrent configuration edits remain unmeasured on physical ESP32/C3/S3/C5/C6 boards.

## Phase A admission correction

New configurations can save at most 8192 bytes of HTTP URL, header and body content combined. This includes inline requests and private details retained by disabled actions. Using the measured 12-byte allocation header and three terminators per external request, the calculated bound for resident packed allocations on C3 is **8672 requested bytes** (8192 content bytes plus up to 32 × 15). This excludes allocator overhead, edit or worker buffers and earlier valid profiles retained during recovery.

The conservative codec reservation is 15,213 bytes on C3 (64 credential slots) and 22,573 bytes on 128-credential targets. It covers the maximum supported legacy profile, including four keypads and Lock rules, eight outputs, 32 action slots, the target's credential slots, maximum labels and maximum-length MQTT fields. An HTTP action adds only the excess of its nine v4 field bytes plus content over its slot's 160-byte MQTT allowance. The reservation must fit within 24,576 bytes. The actual encoding and NVS space checks remain in force.

The seven-request measurement below is historical. That fixture exceeds the corrected admission limits. Earlier valid profiles load without rewriting or removing their settings. Edits can preserve or reduce each over-budget usage until the profile is within bounds.

## HTTP editor and Bearer authentication

The editor read captures one action and retains its packed request while building the private JSON response. A Bearer line is removed in a request-sized header copy. Unambiguous saved request tokens stay in the packed Authorization line. A new token adds that line's bytes and any separator to the same header, request and profile budgets. Saving a generated header uses at most 1025 temporary bytes for the merged header string. The 208-byte action record, SKAP versions and worker resource limits stay the same. These are storage and allocation bounds. Integrated heap and stack peaks for the private editor endpoint have not been measured on hardware.

## Phase A versus `eff71b4`

The pinned ESP-IDF v6.0.3 builds use a 1,900,544-byte OTA slot. The C3 DWARF reports a 208-byte action record and a 17,392-byte access settings record in both revisions. The C3 `app` symbol remains 19,664 bytes. The pointer fits inside the MQTT/HTTP union on 32-bit targets. The 64-bit host record grows from 208 to 216 bytes because of pointer alignment.

### Firmware measurements

Local builds used separate source snapshots for the baseline and Phase A. Application image sizes are padded `skac.bin` sizes. Static RAM is the SDK linker size for the listed RAM region.

| Target | Baseline image | Phase A image | Increase | OTA margin | Static RAM in both builds |
| --- | ---: | ---: | ---: | ---: | ---: |
| ESP32 | 1,351,696 B | 1,355,664 B | 3968 B | 544,880 B | 86,383 B DRAM |
| ESP32-C3 | 1,437,360 B | 1,441,456 B | 4096 B | 459,088 B | 155,313 B DRAM |
| ESP32-S3 | 1,344,912 B | 1,348,752 B | 3840 B | 551,792 B | 160,100 B DIRAM |
| ESP32-C5 | 1,668,256 B | 1,672,112 B | 3856 B | 228,432 B | 184,881 B HP SRAM |
| ESP32-C6 | 1,664,032 B | 1,667,920 B | 3888 B | 232,624 B | 199,549 B DIRAM |

Reproduce the linker totals with `scripts/build.sh TARGET build size` for each revision and target, using separate `SKAC_BUILD_ROOT` directories.

### Settings heap and persistence

Host allocator instrumentation measured the requested bytes for live settings, compact pre/post snapshots and the 2048-byte persistence scratch buffer in the sparse edit path. The figures exclude allocator overhead, the cJSON tree, SDK NVS and transport allocations. The short fixture uses all 153 inline content bytes. The large fixture uses 512 URL bytes, 512 header bytes and 2048 body bytes.

| Fixture and edit | Compact bytes at `eff71b4` | Phase A compact bytes | Phase A idle requested heap | Edit peak at `eff71b4` | Phase A edit peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Empty profile, reset | 50 | 50 | 0 | 3104 | 2196 |
| One inline request, rename | 230 | 233 | 0 | 3104 | 2564 |
| One inline request, replace | 232 | 235 | 0 | 3104 | 2566 |
| One large request, rename | — | 3152 | 3087 | — | 5537 |
| One large request, replace | — | 3154 | 3087 | — | 8626 |
| Seven large requests, rename via snapshot fallback (historical over-budget profile) | — | 21776 | 21609 | — | 25595 |

The zero-idle figures cover request storage. An enabled HTTP action still starts one worker with a 6144-byte stack and eight 40-byte queue entries, plus FreeRTOS control blocks and allocation overhead. A long request allocates `12 + URL + headers + body + 3` bytes before allocator overhead, up to 3087 bytes. A rename retains the same allocation. Replacement can retain both old and new request data until the transaction and any already-submitted job release their references. Dense edits first try a 17,392-byte target candidate which shares unchanged allocations. The snapshot fallback above adds 3986 requested bytes above the seven-request idle profile on the host.

The 24 KiB codec cap allows up to twelve 2048-byte chunks per bank. Two maximum banks contain 49,152 bytes of profile payload before chunk metadata, NVS overhead and GC headroom. Seven requests in the measured fixture use 43,552 bytes of payload in two banks. The `config` partition has 65,536 bytes shared with other settings and history. The size cap, 32 action slots and NVS headroom are distinct limits.

The C3 keeps its 8 KiB configuration JSON cap. The opted-in HTTP action save accepts JSON under 20 KiB. Fully escaped request content alone can reach 18,432 wire bytes. Pinned cJSON allocates each string based on its scanned encoded size minus escape introducers. A fully `\uXXXX`-encoded 3072-byte request can therefore use about 15 KiB of string space while the roughly 18 KiB receive body is still live. The server frees the body before editing settings. Fragmentation, live external requests and concurrent network services can constrain saves. Physical C3 populated-profile heap and latency remain unmeasured.

### Worker and SDK transport

The Phase A C3 build allocates 384 bytes in the compiled `http_worker` frame and 256 in `access_http_send`, down from 528 and 384. These are compiled frame sizes. The worker stack remains 6144 bytes. The worker retains the URL and source body, allocates a mutable header copy of up to 1025 bytes only for external requests, and allocates an expanded body of up to 2049 bytes. A queued job holds an action ID and admission metadata. These allocations occur only after a worker selects a committed action.

In the pinned SDK, the request line must fit in the TX buffer. Headers paginate, and strict header buffer checking rejects an entry that cannot fit. Phase A sizes TX to the greater of 512 bytes and URL length plus header length plus 64, at most 2112 bytes for a saved request. RX stays at 512 bytes. Request bodies use repeated native writes on the same connection. No retry or TLS policy changed.

The C3 QEMU plaintext fixture exercised a 1024-byte URL, 1024-byte headers field and 2048-byte body in the same synthetic POST. This exceeds the combined storage limit to cover all three transport maxima together. A second request sent DELETE to a 1024-byte URL with empty custom headers and body. Both loopback endpoints returned HTTP 204 and verified request bytes.

| Request | Free before | Minimum free | Free after | Peak decrease | Stack headroom |
| --- | ---: | ---: | ---: | ---: | ---: |
| Maximum fields POST | 295,964 B | 284,676 B | 295,612 B | 11,288 B | 4424 B |
| Maximum URL DELETE | 295,612 B | 288,128 B | 295,400 B | 7484 B | 4424 B |

The fixture used static request buffers and the standalone C3 network stack. The earlier short TLS measurement below remains historical evidence. Phase A has no integrated TLS high-water or physical resource measurement.

## Original HTTP implementation baseline

The baseline for the following historical measurements is `3e8ea72`, immediately before HTTP Actions. Firmware and installer checks use the pinned ESP-IDF v6.0.3 and the existing 1,900,544-byte OTA slot. HTTP shares the existing MQTT configuration union. The action metadata record stays at 208 bytes for each of the 32 action slots.

## Flash and static RAM

The following are application image sizes from the two private five-target bundles, in bytes. At `b476b80` all five firmware builds, both installer packages, the browser suite and the host suite passed. [Private CI run](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/47053942461)

| Target | Baseline image | HTTP image | Increase | OTA margin |
| --- | ---: | ---: | ---: | ---: |
| ESP32 | 1,342,352 | 1,351,024 | 8,672 | 549,520 |
| ESP32-C3 | 1,427,664 | 1,436,608 | 8,944 | 463,936 |
| ESP32-S3 | 1,335,648 | 1,344,032 | 8,384 | 556,512 |
| ESP32-C6 | 1,654,256 | 1,663,280 | 9,024 | 237,264 |
| ESP32-C5 | 1,658,496 | 1,667,520 | 9,024 | 233,024 |

Local builds of baseline `3e8ea72` and the firmware with the measured stack size, `b476b80`, gave these IDF linker-map totals. The increase is 72–80 bytes across the five targets. Worker stack and queue allocations are accounted for separately below. To reproduce, run `scripts/build.sh TARGET build size` from each revision with separate empty `SKAC_BUILD_ROOT` directories.

| Target and IDF memory region | Baseline static use | HTTP static use | Change |
| --- | ---: | ---: | ---: |
| ESP32 DRAM | 86,311 B | 86,383 B | +72 B |
| ESP32-C3 DRAM | 155,241 B | 155,313 B | +72 B |
| ESP32-S3 DIRAM | 160,020 B | 160,100 B | +80 B |
| ESP32-C5 HP SRAM | 184,809 B | 184,881 B | +72 B |
| ESP32-C6 DIRAM | 199,477 B | 199,549 B | +72 B |

An enabled HTTP action allocates a single worker and eight 40-byte queue entries. The worker releases the queue and exits after the last HTTP action is disabled or removed and outstanding work has drained. The selected worker stack is 6,144 bytes, giving 6,464 bytes for stack plus queue entries before FreeRTOS control blocks and allocator overhead. The original native client requested 512 bytes each for its TX and RX buffers during a request.

## ESP32-C3 emulated transport

The Espressif QEMU v9.2.2 C3 bench ran the production `access_http_send.c` with the pinned SDK, dynamic mbedTLS buffers, certificate date verification and a synthetic RSA-2048 CA added only to the bench trust bundle. An isolated virtual Ethernet interface forwarded three ports to loopback servers. The bench sent one short POST per endpoint, with a 3000 ms SDK timeout. Its two caller stack frames totalled 528 bytes, matching the C3 disassembly of `http_worker`. That worker calls the transport on the same task.

With a 4,096-byte stack, plaintext succeeded and the verified TLS handshake overflowed the stack. With an 8,192-byte stack, both returned HTTP 204 and TLS left 3,968 bytes untouched. The following run repeated the measurement at the selected 6,144 bytes. Free heap was sampled immediately before the request, at the interval minimum using the SDK heap monitor, and immediately after cleanup.

| Request | Result | Free before | Interval minimum | Free after | Peak decrease | Task stack remaining |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| HTTP | 204 | 301,100 B | 294,968 B | 300,748 B | 6,132 B | 4,312 B |
| HTTPS, trusted name | 204 | 300,748 B | 281,496 B | 299,100 B | 19,252 B | 1,920 B |
| HTTPS, wrong server name | TLS failure | 299,100 B | 280,532 B | 299,100 B | 18,568 B | 1,920 B |

The heap readings include the emulated controller's concurrent TCP/IP stack. Stack remaining is the task's cumulative high-water measurement. The samples describe short connections to the synthetic endpoints. Immediate post-close readings include TCP/IP lifetime effects and do not establish long-term memory recovery.

The bench source and runner are in [`tests/qemu/http_tls`](../../tests/qemu/http_tls/README.md). They were recovered unchanged from the original work directory. The only edits replace the fixed clock and stack size with generated values. A build-only reproduction with ESP-IDF v6.0.3 produced the same SDK configuration as the recorded run, apart from the certificate path. The emulator measurements were not repeated.

### Representativeness

The bench is a standalone image. It omits Wi-Fi, BLE, MQTT, the web server, SKAC tasks and their heap fragmentation, and so does not represent integrated firmware peaks or largest free block. The worker stack frame was matched to the C3 disassembly of `http_worker`. The 1,920 bytes of remaining stack is therefore the relevant C3 result. Removing the MQTT edit gate from `http_worker` changed only lock calls and adds no stack buffer. Xtensa ESP32 stack use was not measured. A deeper certificate chain or larger server certificates can increase both stack and heap use.

## Remaining hardware acceptance

Measure repeated short and maximum configured HTTP and verified HTTPS requests on the Relay AC X2 and SuperMini with BLE, MQTT and the normal web UI active. Use a harmless synthetic endpoint, record free heap, minimum free heap, largest block, worker stack headroom and concurrent keypad latency. Certificate chain length and endpoint behavior can change the peak. S3, C6 and C5 retain build-only qualification.
