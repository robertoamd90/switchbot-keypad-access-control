# Access profiles: resource measurements

Measurements for [ADR-045](../DECISIONS.md#adr-045--access-profiles-and-per-keypad-default-access) (16 shared profiles replace one rule per credential; per-keypad Default access), against the v0.1.0-beta.4 baseline (`679f25c`). ESP-IDF v6.0.3, `4m-dev-v2` layout, native builds with `scripts/build.sh <target> size` and `size-components`, on branch `feat/access-profiles` with the web UI change included.

## Firmware image (ELF)

| | ESP32-C3 beta.4 | ESP32-C3 profiles | ESP32 beta.4 | ESP32 profiles |
| --- | ---: | ---: | ---: | ---: |
| `.bss` | 49,616 | 48,208 (−1,408) | 59,280 | 55,824 (−3,456) |
| DRAM used | 153,793 | 152,385 (−1,408) | 83,327 | 79,871 (−3,456) |
| `libaccess_manager.a` `.bss` | 19,002 | 17,594 | 26,682 | 23,226 |
| `libweb_manager.a` total | 67,505 | 70,121 (+2,616) | 65,646 | 68,266 (+2,620) |
| Total image size | 1,472,647 | 1,477,879 (+5,232) | 1,385,830 | 1,390,826 (+4,996) |

The static saving matches the code estimate: 68 rules on the C3 and 132 on the ESP32, 32 B each, replaced by 16 profiles of 44 B and four 16-byte Default access entries. Code grows by about 2.6 KB for the core/API and 2.6 KB for the embedded page. The OTA slot is 1,900,544 B.

## Persisted profile (SKAP v9)

Worst-case reserve computed by `access_persist_budget()` and checked byte-for-byte against the real encoder in `test_http_persistence`:

| | ESP32-C3 | ESP32 |
| --- | ---: | ---: |
| SKAP v8 reserve | 14,821 | 21,541 |
| SKAP v9 reserve | 13,561 | 18,425 |
| Headroom under the 24 KiB limit for HTTP request content | 11,015 | 6,151 |

## Bench controller (ESP32-C3 SuperMini, 2026-12-17)

`GET /api/access/status` on the bench board, application-only OTA from beta.4 to this build. Wi-Fi, keypad association and MQTT settings were preserved. The SKAP v8 access profile failed closed as designed (ADR-042), was reset through the API and recreated: template, one output, one schedule, nine credentials, one profile with one disabled action and Default access on.

| | beta.4 | profiles |
| --- | ---: | ---: |
| `sizeof(access_settings_t)` | 16,120 | 14,712 |
| `sizeof(skac_access_t)` | 9,008 | 7,600 |
| Free heap (idle, after OTA) | 53,668 | 56,744 |
| Largest free block | 40,960 | 45,056 |
| Compact reserve | 14,821 | 13,561 |

Heap readings are single idle samples, not a soak. The minimum-free-heap watermark includes the OTA upload and is not comparable across boots. After a settings-preserving reboot (same image, other slot), the profile, Default access and credentials were unchanged. A compact backup (517 B, SKAP v9) passed on-device validation.

On the device, the API refused: deleting a profile used by Default access, deleting an action used by a profile, turning Default access on with no credential type, and choosing a missing profile.

Following Default access (`0b6aa31`) reuses a reserved value of the existing credential profile byte: no static RAM change. Both controllers took an application-only OTA to it with their configuration preserved (same v9 format). Production C3 after the OTA: free heap 51,908 B, largest block 40,960 B, no storage error.

The maintainer's first physical tests on the production keypad (2026-12-17/18) passed: an unconfigured credential ran Default access, and a learned credential followed it.

Not yet covered: a populated full-capacity load on the device and a long-duration soak.
