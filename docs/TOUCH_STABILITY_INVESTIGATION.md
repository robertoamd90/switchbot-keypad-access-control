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

## Failure paths and priorities

Source locations below refer to firmware d71c696. Priorities reflect impact on local operation and how cheaply the next observation can distinguish causes.

1. **Missed rapid presentations — local access, unresolved.** A follow-up read of the existing 12-event recognition window found three events on the Relay, with a shortest consecutive interval of 9,499 ms, and none on the C3. Neither rejection counter advanced. There is no denominator for physical presentations. A missing second presentation cannot be diagnosed from that window alone.

   On an accepted inbound connection SKAC opens a fresh session and clears it on disconnect (components/touch_manager/touch_manager.c lines 246–276). The first recognized action dispatches once. A duplicate of the immediately previous frame returns its cached response without dispatch, and a distinct second action in that session does not match the expected follow-up (components/skac_touch/skac_touch.c lines 47–107). A rejected session increments the rejection counter. A different failure path queues a recognized event **before** allocating/sending its BLE notification. A notification failure therefore need not increment that counter and does not undo the local dispatch (touch_manager.c lines 165–187). A missing confirmation on the keypad and a missing local action have different meanings. The 32-entry local queue can also drop on enqueue, revision change or processing age over 2 s (components/access_manager/access_manager.c lines 705–720, 1033–1047). The input-drop total is internal. No evidence identifies any of these paths in the reported misses.

   **Next observation:** for one naturally occurring miss, note the spacing and which controller was handling the Touch. Compare the existing recognition sequence with access-history decision and action outcome at the same uptime. If recognition is absent, distinguish “no new BLE connection” from “input rejected” before changing anything. If recognition is present but no decision exists, expose the existing input-drop count first. Preserve verified-session and duplicate protections.

2. **Transient JSON error — failure stage confirmed, allocation pressure plausible.** The exact English text has one firmware source. The HTTP response helper emits it when cJSON cannot print the reply (components/web_manager/web_manager.c lines 105–119). An invalid POST body follows a different error path. During association the browser pauses SSE and heavy polling but still requests GET /api/keypad every two seconds. It shares an in-flight request within a tab. A failed refresh writes the error to the wizard status, which a later successful progress response can replace (components/web_manager/index.html lines 519–524, 544–563, 1067–1086). The status read constructs the whole tree including nearby devices and up to 12 recent events, then allocates the print buffer while the tree is still live (components/touch_manager/touch_manager.c lines 642–655, 729–749). A separate browser and the cloud worker can add pressure. The UI error alone does not establish that the pairing job failed. The sampled boot minima support investigating allocation pressure but do not identify the request, peak overlap or failed block size.

   **Smallest correction if confirmed:** identify the failed route in the browser Network panel on recurrence without exporting a HAR containing login data. If needed, record route and free/largest heap only on serialization failure. If the wizard poll is responsible, return just the progress fields during active pairing. Keep the existing detailed snapshot elsewhere. Avoid tuning poll or TLS parameters from a boot minimum.

3. **Discovery and association — two different failure stages.** Login completion, the battery timer and the UI all request scans. An admitted scan clears prior candidates and actively listens for 5 s with interval/window 160/80 and duplicate filtering off. The UI receives only candidates matched to account devices. Thus candidate reports are neither unique devices nor proof of a visible match (components/touch_manager/touch_manager.c lines 109–118, 362–389, 463–465, 729–737). Overlap explains six refused scan requests in these samples. It does not explain an admitted scan missing the selected Touch. If a wizard request overlaps an existing scan, the minimal UX correction to evaluate is to show its progress and results.

   The specific “Cannot connect to selected Touch” message is later. The pair worker first fetches the key over HTTPS and stages a local candidate, so a discovery report can precede the actual connection attempt by the duration of both operations. The message covers an immediate GAP start failure, unsuccessful completion/disconnect, or expiry of the callback wait. The GAP request is 8 s and the application wait is 10 s. This occurs before remote GATT discovery or provisioning writes (touch_manager.c lines 505–525 and components/touch_manager/touch_pair.c lines 25–49, 129–144). On recurrence, use the existing “central connect failed” start/completion codes, pairing step and elapsed time since sighting. The completion value is prefilled with a timeout, so interpret the start code first. There are no incident codes here to distinguish peer availability, resource failure or radio contention.

## What changed relative to 42b8992

The diff through d71c696 leaves the session decoder, central pairing implementation, association UI, scan timing and coexistence defaults unchanged. Commit 3eab5ad changed host startup readiness and added a one-second timer check for a *failed* advertising start. Successful active advertising returns immediately. Advertising enables a paired Touch to reach SKAC during local use. It is distinct from SKAC scanning for a Touch or initiating a provisioning connection. Neither the scan counters nor an idle ready flag measure advertising downtime. Check the existing advertising warning around a miss before attributing one to that change.

Commit 74cf5ee removed duplicate login-account staging. It did not remove the independent wizard snapshot allocation. Commit d71c696 moved a requested Wi-Fi scan onto the existing worker. Software Wi-Fi/BLE coexistence remains enabled in configs/sdkconfig.defaults, and the association poll does not request Wi-Fi scans. A coincident scan from another page is possible, but no incident records show such overlap. The maintainer observed working physical access during an actual Wi-Fi scan. Leave that path unchanged. MQTT was unconfigured in both snapshots.

**Conclusion.** The evidence localizes two messages to their respective failure stages and quantifies scan admission and low heap on both boards. It does not establish a new firmware regression as the cause of the reported misses. The next useful evidence is one time-correlated failure, with the other controller's connection state noted for this single-Keypad bench. No timeout, retry, radio, or protocol changes are justified by these samples.

## Association progress allocation follow-up

The wizard requests `GET /api/keypad/progress`. During login and pairing the route builds only progress fields. Once idle it serves the full snapshot so candidate selection, error details and credential verification use current data. `GET /api/keypad` still serves the full diagnostics snapshot. JSON response failure returns HTTP 500 and logs the route path, free 8-bit heap and largest block at report time. Request arguments and payloads are excluded.

The host regression compares the full and compact responses for identical synthetic state using the pinned cJSON code. It records peak live requested bytes from tree creation through serialization. The hooks model buffer growth with separate allocations and exclude allocator metadata. These are 64-bit host measurements with no TLS worker, so the numbers describe the response alone.

| Fixture | Full peak | Progress peak | Full JSON | Progress JSON |
| --- | ---: | ---: | ---: | ---: |
| Login with no paired devices or events | 4,769 B | 840 B | 709 B | 115 B |
| Pairing with four paired devices, eight candidates and 12 recent events | 33,049 B | 848 B | 4,878 B | 119 B |

This removes 3,929 B (82%) and 32,201 B (97%) of peak host allocations in those fixtures. Physical reproduction of the transient error and an on-device heap comparison remain open.
