# MQTT payload resource measurements

Measurements for [ADR-046](../DECISIONS.md#adr-046--mqtt-payloads-match-the-http-body) (MQTT payloads up to 2048 bytes, multi-line) against the v0.1.0-beta.6 merge (`5c3315c`). Local ESP-IDF v6.0.3 builds, `4m-dev-v2` layout, 2026-12-27. Nothing here ran on a board.

## Firmware image and static RAM

| | ESP32-C3 before | ESP32-C3 after | ESP32 before | ESP32 after |
| --- | ---: | ---: | ---: | ---: |
| `.bss` | 48,208 | 48,208 | 55,824 | 55,824 |
| DRAM used | 152,385 | 152,385 | 79,871 | 79,871 |
| Total image size | 1,478,637 | 1,480,025 (+1,388) | 1,391,670 | 1,392,886 (+1,216) |

The action record stays at 208 bytes (static assertion). The ESP32-S3, C6 and C5 also build without warnings; the smallest margin in the 1,900,544-byte OTA slot is the C5's, at 189,168 bytes.

## `mqtt-output` stack

Compiled frame of `mqtt_publish_under_edit_lock`, from the ELF disassembly:

| | Before | After |
| --- | ---: | ---: |
| ESP32-C3 | 736 B | 256 B |
| ESP32 | 736 B | 240 B |

The expansion buffer moved to the heap. The task stack stays at 4,096 bytes.

## Heap (calculated)

- **Resident:** none for payloads up to 91 bytes. A longer payload requests 15 bytes plus its length, at most 2,063 bytes. The 8192-byte content limit is shared with HTTP, so the bound for all resident requests and payloads stays at 8,672 requested bytes.
- **Publishing:** the exact expanded size plus one byte, at most 2,049 bytes, released when the publish call returns. One publication runs at a time. The pinned `espressif/mqtt` 1.0.0 client sends a QoS 0 message larger than its 1,024-byte buffer in pieces through that buffer, without an outbox copy (`mqtt_client.c`, `esp_mqtt_client_publish`).
- **Saving:** the same as an HTTP body of equal size: request body, parsed JSON, the new allocation and, in JSON mode, an expansion buffer of at most 2,049 bytes.

These figures exclude allocator overhead.

## Persisted profile (SKAP v9)

| | ESP32-C3 | ESP32 |
| --- | ---: | ---: |
| Worst-case reserve before | 13,561 | 18,425 |
| Worst-case reserve after | 13,433 | 18,297 |
| Headroom for HTTP content and long payloads | 11,143 | 6,279 |

The reserve falls by 128 bytes because the inline payload field is 4 bytes shorter in each of 32 slots. A 95-byte payload counts those 4 bytes as content instead.

`test_rule_golden` checks compatibility with v0.1.0-beta.6: its four digests come from the beta.6 encoder run on profiles with 95-byte payloads, and the new encoder produces the same bytes.

## Not yet measured

On the bench boards, with BLE, MQTT (plain and TLS) and the web UI active: free heap, largest block and `mqtt-output` stack headroom while publishing a 2048-byte payload, and the time the edit gate is held.
