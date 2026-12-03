# HTTP action resource measurements

The baseline is `3e8ea72`, immediately before HTTP Actions. Firmware and installer checks use the pinned ESP-IDF v6.0.3 and the existing 1,900,544-byte OTA slot. HTTP shares the existing MQTT configuration union. The action metadata record stays at 208 bytes for each of the 32 action slots.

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

An enabled HTTP action allocates a single worker and eight 40-byte queue entries. The worker releases the queue and exits after the last HTTP action is disabled or removed and outstanding work has drained. The selected worker stack is 6,144 bytes, giving 6,464 bytes for stack plus queue entries before FreeRTOS control blocks and allocator overhead. The native client requests 512 bytes each for its TX and RX buffers during a request.

## ESP32-C3 emulated transport

The Espressif QEMU v9.2.2 C3 bench ran the production `access_http_send.c` with the pinned SDK, dynamic mbedTLS buffers, certificate date verification and a synthetic RSA-2048 CA added only to the bench trust bundle. An isolated virtual Ethernet interface forwarded three ports to loopback servers. The bench sent one short POST per endpoint, with a 3000 ms SDK timeout. Its two caller stack frames totalled 528 bytes, matching the C3 disassembly of `http_worker`. That worker calls the transport on the same task.

With a 4,096-byte stack, plaintext succeeded and the verified TLS handshake overflowed the stack. With an 8,192-byte stack, both returned HTTP 204 and TLS left 3,968 bytes untouched. The following run repeated the measurement at the selected 6,144 bytes. Free heap was sampled immediately before the request, at the interval minimum using the SDK heap monitor, and immediately after cleanup.

| Request | Result | Free before | Interval minimum | Free after | Peak decrease | Task stack remaining |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| HTTP | 204 | 301,100 B | 294,968 B | 300,748 B | 6,132 B | 4,312 B |
| HTTPS, trusted name | 204 | 300,748 B | 281,496 B | 299,100 B | 19,252 B | 1,920 B |
| HTTPS, wrong server name | TLS failure | 299,100 B | 280,532 B | 299,100 B | 18,568 B | 1,920 B |

The heap readings include the emulated controller's concurrent TCP/IP stack. Stack remaining is the task's cumulative high-water measurement. The samples describe short connections to the synthetic endpoints. Immediate post-close readings include TCP/IP lifetime effects and do not establish long-term memory recovery.

The bench source and runner are in [`tests/qemu/http_tls`](../tests/qemu/http_tls/README.md). They were recovered unchanged from the original work directory. The only edits replace the fixed clock and stack size with generated values. A build-only reproduction with ESP-IDF v6.0.3 produced the same SDK configuration as the recorded run, apart from the certificate path. The emulator measurements were not repeated.

### Representativeness

The bench is a standalone image. It omits Wi-Fi, BLE, MQTT, the web server, SKAC tasks and their heap fragmentation, and so does not represent integrated firmware peaks or largest free block. The worker stack frame was matched to the C3 disassembly of `http_worker`. The 1,920 bytes of remaining stack is therefore the relevant C3 result. Removing the MQTT edit gate from `http_worker` changed only lock calls and adds no stack buffer. Xtensa ESP32 stack use was not measured. A deeper certificate chain or larger server certificates can increase both stack and heap use.

## Remaining hardware acceptance

Measure repeated HTTP and verified HTTPS requests on the Relay AC X2 and SuperMini with BLE, MQTT and the normal web UI active. Use a harmless synthetic endpoint, record free heap, minimum free heap, largest block, worker stack headroom and concurrent keypad latency. Certificate chain length and endpoint behavior can change the peak. S3, C6 and C5 retain build-only qualification.
