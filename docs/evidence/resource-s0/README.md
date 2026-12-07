# Resource plan S0 device evidence

Raw outputs of `scripts/s0-scenario.py` (log rows plus summary). The firmware is S0 at `367ba79` on both bench boards, installed by application-only OTA to `ota_1`. The profile is synthetic and at full capacity: the existing items are kept, and marked `S0 synthetic` HTTPS GET actions and nonexistent-reference PIN credentials fill the remaining capacity. Each iteration runs:

- a Manual Test of the first synthetic HTTPS action;
- 200 ms later, parallel `GET /api/access`, `/api/keypad` and `/api/history`;
- one SSE viewer, open for the whole run;
- every tenth iteration, a credential save.

The runs use no keypad presses, no SwitchBot login and no MQTT reconnect.

| File | Board | Notes |
| --- | --- | --- |
| `c3-no-tls-target-load.json` | C3 SuperMini, 64/64 credentials, 32/32 actions | The target was `example.com`, whose TLS never completed on the device, even at idle. Valid for web/save load only. |
| `c3-tls-load.json` | Same | The target was `https://account.api.switchbot.net/`, an unauthenticated GET that answers 404 once the handshake completes. This is the S0 TLS baseline. |
| `esp32-tls-load.json` | Relay ESP32, 128/128 credentials, 32/32 actions, MQTT up | Same TLS target, which answered 403. This is the S0 TLS baseline. |
| `esp32-s1a-tls-load.json` | Relay ESP32, S1a firmware `63c7bc266686` | Run with the per-event read `/api/access/live`, the S1a UI model. |
| `c3-s1a-tls-load.json` | C3, S1a firmware `1b38ab72ea4c` | Same as above. |
| `esp32-s2a-full-read-tls-load.json` | Relay ESP32, S2a firmware `9bd7d32ac4c7` | Worst case: a full `/api/access` read on every event. |
| `esp32-s1b-full-read-tls-load.json` | Relay ESP32, S1b firmware `df0ea48e4372` | Full `/api/access` read on every event; refused saves retried every 2 s. |
| `c3-s1b-full-read-tls-load.json` | C3 SuperMini, S1b firmware `e39780f26cbb` | Same scenario, run in parallel with the ESP32. |
| `esp32-s3a-full-read-tls-load.json` | Relay ESP32, firmware `84c316a10018` | Same scenario after the SSE stack and edit-candidate fixes. |
| `c3-s3a-full-read-tls-load.json` | C3 SuperMini, firmware `f856926c5f25` | Same, in parallel. |
| `esp32-per-read-attribution.txt` | Relay ESP32 | Free heap and since-boot minimum before and after a single read, with the board rebooted by same-image OTA between reads. The last two lines are after S2b on both boards. |
| `esp32-s2b-read-admission-load.json` | Relay ESP32, firmware `e6e35b6ac29b` | Streamed status, and heavy reads refused while TLS runs; refused reads retried as the UI does. |
| `c3-s2b-read-admission-load.json` | C3 SuperMini, firmware `335e0253378b` | Same, in parallel. |
| `esp32-tls-only.json`, `esp32-reads-only.json`, `c3-tls-only.json` | Isolation runs (30 iterations, `S0_READS`/`S0_TEST`/`S0_SAVES` switches) after a same-image reboot | TLS alone: ~30 KB on the ESP32, ~25 KB on the C3. |
| `esp32-gated-reads-load.json` | Relay ESP32, firmware `efdd3b617cd6` | Heavy reads, including `/api/keypad`, hold the TLS gate. Criterion 3 passes. |
| `c3-gated-reads-load.json` | C3 SuperMini, firmware `51248e59f292` | Same firmware; one Wi-Fi RX burst still dropped the minimum heap to 1,304 B. |
| `c3-rxcap-load.json` | C3 SuperMini, firmware `452e0e73951e` (dynamic RX buffers 12) | 200 events; all criteria of the partial scenario pass. |
| `esp32-acceptance-46min.json` | Relay ESP32, firmware `efdd3b617cd6` (commit `ab07682`) | 100 events 18 s apart (36.8 min) plus 10 min idle. All partial-scenario criteria pass. |
| `c3-acceptance-46min.json` | C3 SuperMini, firmware `452e0e73951e` (same commit) | Same, in parallel. |
| `esp32-assisted-acceptance-load.json` | Relay ESP32, firmware `c257dd6c6616` | Full scenario with the maintainer: HTTPS to a working endpoint, MQTT up, keypad presses, SwitchBot login, broker restart. Criteria 2 and 3 fail. |
| `c3-assisted-acceptance-load.json` | C3 SuperMini, firmware `22298d58dbe0` | Same, with MQTT enabled and a synthetic GPIO pulse every 5 events. Criteria 2, 3 and 4 fail. |
| `esp32-ordinary-use.json`, `c3-ordinary-use.json` | Same firmware | 5 minutes of ordinary use: UI reads every 5–20 s, one HTTPS action every 30 s. Read latency and HTTPS outcomes. |
| `assisted-acceptance-notes.txt` | Both boards | Session steps, keypad outcomes, network finding, idle sample and the restore integrity check. |
| `c3-mqtt-46min.json` | C3 SuperMini, firmware `22298d58dbe0` (`ota_1`) | The 46-minute duration run (100 events 18 s apart plus 10 min idle) with MQTT enabled, HTTPS to a working endpoint, and synthetic GPIO pulse and MQTT Manual Tests every 5 events. Configuration restored and verified afterwards. |
