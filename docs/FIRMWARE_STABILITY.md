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

## Results through the first OTA

Both boards validated their new OTA slot (0x210000) running images built from `3c3cc63`. The Relay retained its access profile, revision and pairing. On the C3, the active pairing was generation 6 but the stored access profile still described generation 2. After boot, three old credential mappings and four rules reappeared in the configuration view. Previously the event worker reconciled generations only on the next verified event. The observed discrepancy concerns policy visibility and persistence. No execution using an obsolete credential was observed.

The correction in `c89f175` reconciles the loaded pairing records before BLE or HTTP startup and when a successful pairing has been saved. The same binding operation invalidates outstanding policy revisions and removes only the changed keypad's previous credentials and Lock grants. Repeated reconciliation leaves the revision unchanged. The pairing store remains authoritative after power loss even if no further edit writes the access profile. The startup loader now decodes directly into its unpublished profile, removing the temporary 26,608-byte (classic) or 17,392-byte (C3) copy. Driver initialization follows validation, and unreadable profiles are discarded.

On the Relay running `3c3cc63`, account-ready was observed after a real login. Five of five BLE scans completed with eight candidate reports in total and no reported start, stop or reset errors. Candidate reports can repeat and do not count distinct devices or successful associations. With one open SSE client, five cycles creating, editing and deleting an unassigned disabled MQTT action passed (15/15 writes). The smallest sampled largest block was 19,456 B, below the old 26,608 B requirement. The access profile contents and pairings matched before and after the sequence, apart from the expected edit revision. No action was executed. A separate preflight declined to start a run while a Touch operation was active.

Limits: submitted access-policy transactions still need enough total heap for their compact images and NVS staging. Live binary restore still uses a full candidate. These short measurements establish neither maximum-population latency nor sustained login/association reliability.
