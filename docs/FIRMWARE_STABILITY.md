# Firmware stability investigation

Base `48c4e4a`. The classic ESP32 Relay AC X2 is the primary target. The C3 SuperMini is the regression reference. Production readiness remains open.

## Baseline before updates

Read-only responses from the configured boards on 2026-11-29. Both report `0.1.0+4m-dev-v2`, layout `4m-dev-v2`, validated OTA slot at 0x40000. This firmware reports a shared version and no build digest, so its exact Git commit cannot be inferred from that endpoint.

| Board | Uptime (s) | Free heap (B) | Largest block (B) | Minimum free (B) | In-memory profile (B) | Stored profile (B) | Revision |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Relay AC X2 | 468 | 50,332 | 31,744 | 4,304 | 26,608 | 349 | 21 |
| SuperMini | 2,816 | 51,116 | 20,480 | 592 | 17,392 | 379 | 247 |

Both reported one associated keypad, no active output, no active BLE connection and no pending association. Minimum free is a boot-lifetime low-water mark. These single samples do not establish the cause or timing of that low-water mark.

The maintainer previously observed a classic ESP32 edit failure with about 49 KB free and 20 KB contiguous. The edit path at this base allocates 26,608 contiguous bytes before inspecting the requested change. Closing a browser or rebooting can change the size of the largest block without fixing that dependency. Earlier successful logins (five on C3, two on classic ESP32) predate this investigation.

## Physical acceptance

Record build identity, board, uptime, attempts, failures, free heap and largest block before and after each sequence. Compare like workloads with the same browser connections. Check ordinary edits, failed writes and recovery independently of login and BLE. Track trends between repeated operations after worker cleanup. Test one keypad controller at a time during active BLE work. Preserve pairings, Wi-Fi and existing grants. Physical output actuation, deliberate network outages and fresh pairing with a second isolated keypad require a suitable test setup. Keep account credentials and device configuration out of the evidence.
