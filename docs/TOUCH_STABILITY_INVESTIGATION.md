# Keypad Touch stability investigation at d71c696

The maintainer observed a transient “json error” during association, discovery taking more attempts, occasional connection failure and missed rapid credential presentations on both targets. These observations lack per-attempt timestamps or a matched earlier-firmware control. During the separately reported Wi-Fi scan, HTTP took about 4.6 s and physical keypad/GPIO operation continued.

## Physical evidence

One sequential GET each of /api/system, /api/access/status and /api/keypad on each development controller. Running ELF prefixes matched the d71c696 builds. No operation was initiated. All counters below are boot/session observations, not incident traces.

| Measurement | Relay AC X2 (ESP32) | SuperMini (ESP32-C3) |
| --- | ---: | ---: |
| App ELF prefix | 4258c4dce538 | 1848d03c0fe7 |
| Uptime at heap sample | 552.7 s | 1151.2 s |
| Free / largest contiguous / boot minimum free, bytes | 48,452 / 40,960 / 832 | 50,016 / 17,408 / 672 |
| BLE scan requests / starts / completions | 9 / 6 / 6 | 13 / 10 / 10 |
| Requests blocked by an active scan | 3 | 3 |
| Candidate reports / overflow reports | 15 / 0 | 46 / 0 |
| Last scan duration | 5015 ms | 5003 ms |
| Scan start failures / stop failures / reset aborts | 0 / 0 / 0 | 0 / 0 / 0 |

At sampling both hosts were ready, disconnected, idle for scanning and account loading, with MQTT unconfigured and an aggregate keypad rejection count of zero. Every admitted scan completed. Multiple requests overlapped active scans on both devices. Counts cover background and foreground activity together. They cannot establish who requested a scan, whether the selected Touch appeared in a particular scan or whether a connection succeeded.

Both devices had less than 1 KiB of total free heap at some point since boot. The largest-block samples were taken later and cannot identify the failed allocation or the operation responsible. On earlier Relay firmware 3c3cc63 the recorded boot minimum was already 660 B. The [earlier stability measurements](FIRMWARE_STABILITY.md) also record five completed Relay scans with eight candidate reports. Different workloads, observation windows and radio conditions preclude a discovery-rate comparison.
