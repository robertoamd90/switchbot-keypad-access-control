# Following credentials on one Keypad Touch connection

Field observation on the maintainer's ESP32-C3 SuperMini at the gate, 2026-12-10/11, Keypad Touch generation 16, development builds `0.1.0-beta.2.dev.1` to `dev.6`. Released in [v0.1.0-beta.3](../releases/v0.1.0-beta.3.md). Credential values, keys, nonces and frames were never logged. Data were read through the local API only; the MQTT broker was not accessed.

## Symptom

A second credential presented within about 4 s of an accepted one turned the keypad red, or left it blinking. This was point 1 of the [Touch stability investigation](TOUCH_STABILITY_INVESTIGATION.md), unresolved until now.

## What the keypad does

The keypad keeps its BLE connection for about 3.8 s after an event (median from connect to verified event 1.6 s; disconnect about 3.8 s after the event). A following credential reuses that connection:

1. it sends a new opening frame, as at the start of a connection;
2. it does **not** adopt the nonce in SKAC's reply: the following action and polls continue the running GCM counter of the connection.

Each development build added one observation, from the rejection categories that dev.3 wrote to the console:

| Build | SKAC behaviour after an action | Field result |
| --- | --- | --- |
| beta.2 | one action per connection; a new opening was rejected | second credential red |
| dev.3 | new opening answered with a fresh random nonce | new opening seen; next action failed authentication 200 ms later |
| dev.4 | as dev.3, plus two frames under the previous counter | second credential accepted under the previous counter; third failed |
| dev.5 | new opening answered with the running counter; at most four actions | four credentials in a row accepted; fifth rejected by the cap |
| dev.6 | no action cap; 15 s deadline restarts at each verified action | bursts of four and more accepted; no rejection since boot |

## Decision in v0.1.0-beta.3

- A new opening after an action is answered with the next unused counter nonce; the exchange continues under the same counter. Whether the keypad ignores or adopts that reply, the nonce is the same.
- A 12-byte action is accepted after an action; polls stay at most eight per action.
- The 15 s link deadline restarts at each verified action only. Polls and openings do not extend it.
- Unchanged: one context per connection, a fresh random nonce at each new connection, no nonce reuse, exact last-frame deduplication, and termination of the connection at the first invalid frame. An earlier action of the same connection fails authentication (host test).

## Diagnostics kept

- Console: one fixed line per rejection category (time limit, exchange step, header, length, poll limit, poll or action authentication, unsupported command, internal). Category only.
- Recent keypad events: connection RSSI read at the action frame, BLE connections opened for the event (0 means a following credential on the same link; reconnections more than 10 s apart are not counted) and time from connection to event.
- Keypad card: RSSI of the last battery scan.

Signal at this site: event RSSI median -72 dBm (quartiles -78/-69, n=47) with a 6 dBi omnidirectional antenna; a directional antenna gave the same median on its first 12 events. Radio was not the cause of the rejections.

## Resources and validation

- Application image against the beta.2 code: ESP32 +1,376 B (1,384,464 B), ESP32-C3 +1,424 B (1,471,472 B); about 23% of the C3 application partition stays free.
- Static RAM: a few hundred bytes (three fields per recent event, four per keypad); no new allocation, task or queue.
- On dev.6 at the gate: no failed allocation, nimble_host stack minimum 2,332 B unused.
- Host tests cover following credentials with polls, the deadline restart, expiry of an idle link, replay of an earlier action and every rejection category. Local CI core passed at `e54b52f`.
