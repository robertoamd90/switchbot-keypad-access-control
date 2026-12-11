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

1. **Missed rapid presentations — resolved in v0.1.0-beta.3.** A following credential reuses the live connection, which SKAC rejected; see [following credentials](TOUCH_FOLLOWING_CREDENTIALS.md). Original analysis: A follow-up read of the existing 12-event recognition window found three events on the Relay, with a shortest consecutive interval of 9,499 ms, and none on the C3. Neither rejection counter advanced. There is no denominator for physical presentations. A missing second presentation cannot be diagnosed from that window alone.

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

## Post-experiment HTTPS and association failures (feat/touch-beta at 3d3a4c4)

Relay AC X2 (ESP32) bench, MQTT enabled and connected, no HTTP actions, Touch about 1 m away. Local temporary diagnostic builds were used and then removed. The installed image contains only the two corrections below.

**Association, “Cannot connect to selected Touch”.** A read-only central connect probe, using the association's own GAP parameters, connected 10 of 17 times. All seven failures disconnected with HCI 0x3E (connection failed to be established) before any CONNECT event. The successful links discovered the Touch service at handles 14–65535. `touch_pair_run` made one attempt, so it reported this transient link-layer outcome as a connection failure. The earlier conclusion that no retry was justified is superseded by these codes. Provisioning now retries 0x3E and a pre-connection disconnect up to five times with a fresh job generation, and drains stale completion and notification signals between attempts. Timeouts and GAP start errors still fail immediately.

Physical test: 18 dry runs of the real `touch_pair_run` stopped after descriptor discovery, before any GATT write. Eight of them ran immediately after a login TLS session while `/api/keypad/progress` and `/api/keypad` were polled every 0.2 s. All 18 found the rx, tx and CCCD handles (16/18/19). Five attempts in total hit 0x3E and each retry succeeded; one run needed three attempts. Across all samples, 12 of 40 attempts failed with 0x3E. Full provisioning with an account key and verified credential events after association remain to be tested physically.

**SwitchBot HTTPS.** The cloud client reserved an 8 KiB response buffer before `esp_http_client_open()`. The diagnostic reported `MALLOC_CAP_INTERNAL`, which on ESP32 includes about 18 KiB of IRAM that TLS cannot use. Byte-addressable free memory before TLS was about 33 KiB with MQTT enabled. The failing snapshots show about 26 KiB free with a 24 KiB largest block. That reservation left too little contiguous memory for the roughly 17 KiB TLS input record, consistent with `TLS/network connection failed` and a recorded minimum of 24 B. The response buffer is now allocated after the headers: exactly once for a known length, or growing from 2 KiB otherwise. The diagnostic now reports 8-bit internal memory.

Physical test: 5 of 5 login TLS round trips completed with MQTT up. Each used deliberately invalid credentials, so the server rejected the account (HTTP 200, API 2010). The 8-bit minimum during these sessions was 13.0–13.7 KiB, against about 5 KiB before the correction. Free 8-bit memory before TLS was 32.8–35.4 KiB. A real login, device-list, profile and key fetch has not yet been run.

**Not yet explained.** Earlier experiment traces show the Touch opening inbound links to the Relay that SKAC's link layer acknowledges. The Touch then never answered LL_VERSION_IND (0x22 after 40 s) or wrote ATT. This needs a fresh association and physical credential presses to confirm or clear.

**Real association and events.** With both corrections installed, the user completed a real account login, device list, profile and key fetch and keypad association on the Relay. NFC, fingerprint and Lock events were then recognised. A user-created HTTPS POST notification action (action 4, mapped together with the two relay pulses and the MQTT action) returned HTTP 200 with no failures, while MQTT stayed connected. The 8-bit minimum free heap for that boot was 2,672 B, recorded across two associations. This is not adequate headroom.

**Persistent fragmentation after the first TLS session (root cause).** With MQTT up and the HTTP worker present, the Relay idled at about 40 KiB 8-bit free memory with a 34.8 KiB largest block. After one TLS login, free memory was unchanged but the largest block fell persistently to 13.3–16.4 KiB. That is less than one 16 KiB TLS input record plus overhead, consistent with the intermittent `HTTP -1` login and profile failures.

A temporary diagnostic heap walk, which scanned `.data`/`.bss` for owners of the islands, identified the persistent blocks splitting the free region: SDK crypto objects created lazily during the first TLS handshake and never freed. They are the ESP32 parallel SHA engine semaphores (`engine_states[]` for SHA-256 and SHA-384/512) and the mbedTLS MPI lock. Because they are allocated while TLS buffers are live, they land in the middle of the free region. `sha_get_engine_state()` also asserts on allocation failure, so a first creation under heap exhaustion would abort the firmware.

`app_main` now creates these objects first: it takes and releases the MPI lock and the SHA/AES lock on GDMA chips, and try-locks and unlocks the SHA-1/256/384 engines on ESP32. This only creates kernel objects. It initialises no PSA, consumes no entropy and leaves no verification path changed.

Physical test with the clean image (ELF `b6111f08…`), settings preserved (revision 13, 4 actions, 1 keypad, MQTT up):

| State | Largest 8-bit block | 8-bit minimum |
|---|---|---|
| Idle after boot | 38.9 KiB | — |
| After TLS login 1 | 25.6 KiB | 9.8 KiB |
| After TLS login 2 | 25.6 KiB | 9.8 KiB |
| After TLS login 3 | 20.5 KiB | 9.4 KiB |

Before the correction, the largest block fell to 13.3 KiB after the first session.

**Association stack over-reservation.** A real association with the image above recorded an 8-bit minimum of 588 B. The serial log places it in the key-fetch TLS session: 19,884 B free and a 17,408 B largest block before TLS. The `touch-pair` worker was using 6,332 B of its 10,240 B stack. Its own frame was 2,448 B because `save_candidate()` and the post-provisioning save were inlined, keeping their record and wire buffers on the frame throughout TLS. The worker also copied the 1,546 B cloud session onto that frame.

Those buffers are now in `noinline` helpers that run only after TLS. The worker reads `state.account` in place, which is safe because `state.pairing` excludes every writer: login, logout and expiry. The frame is now 96 B and the stack is 6,144 B, matching the login worker, which measures at most about 4.0 KiB with the same TLS path. This frees 4,096 B of heap for the whole key-fetch session. Each cloud request now logs the running 8-bit minimum when it ends.

**Measured boot and task budget (ESP32, temporary diagnostic image, since removed).**

8-bit free memory after each startup stage: 182.9 KiB at the start of `app_main`, then:

| Stage | Consumed |
|---|---|
| Wi-Fi | 46.3 KiB |
| History | 13.9 KiB (RAM ring of 32 × 232 B, queue and worker; the ring was later removed by ADR-039) |
| Access manager | 15.4 KiB |
| Touch/BLE | 36.9 KiB |
| MQTT before connection | 5.5 KiB |
| Web | 14.4 KiB |

With the network connected, idle free memory is about 40 KiB.

Measured unused stack:

| Task | Unused | Total |
|---|---|---|
| httpd | 2,820 B | 8,192 B |
| `http-actions` | 1,936 B | 6,144 B |
| `mqtt-output` | 2,396 B | 4,096 B |
| `access-history` | 1,336 B | 4,096 B |
| `mqtt_task` | 3,788 B | 6,144 B |
| `wifi_work` | 2,940 B | 4,096 B |
| NimBLE host | 2,404 B | 4,096 B |

`local-access` showed 5,508 B unused, but no keypad event had reached `process()` in that boot. Its static frame alone is 3,568 B, mainly the 2,608 B action plan, so it was not reduced.

A login TLS session consumes about 20.0 KiB at peak. Setting `MBEDTLS_SSL_OUT_CONTENT_LEN` to 2048 did not change that peak (20,008 B against 19,952 B), so it was reverted. The project already uses dynamic buffers, no retained peer certificate and no fixed-point ECP tables. NimBLE already releases Classic BT controller memory.

**Concurrent peak still open.** Immediately after a reboot, the keypad reconnected and two events ran the HTTPS action while the browser reloaded `/api/history`. The route failed cleanly with 3,044 B free and a 1,856 B largest block, and the minimum reached 44 B. One TLS session (about 20 KiB) plus a JSON page and event processing exceeds the about 40 KiB idle budget. Reaching an 8 KiB worst-case margin requires either less permanent RAM or serialisation of these peaks. The largest remaining permanent consumers are product-capacity decisions: 128 ESP32 credentials and 132 rules in the 26,608 B access settings, and history retention. They are not changed in this investigation.

Clean candidate ELF `eb6432d4…` is installed on the Relay with settings preserved (revision 16, 4 actions, 1 keypad, MQTT up). After an invalid-credential login TLS session it showed a 6,140 B minimum. The real association and physical-event minimum with this image remain to be measured. The C3 has not been updated.

**Flash-archive history (ADR-039).** ELF `21852558…` removes the RAM history ring. It was installed on the Relay by application-only OTA (now in `ota_1`, 0x210000) with settings and all 24 existing records preserved. Measured results:

- Idle free heap was 48,268 B after boot, with a 47,104 B largest block, against about 40.4 KB before.
- Retention 128 left free heap unchanged (47,812 B against 47,824 B at 32). The previous image only offered 32.
- Unfiltered and keypad-filtered pages took 0.07–0.19 s end to end over HTTP.
- A Manual Test of the HTTP action produced record 25, persisted within one second with no drops or storage errors.
- The minimum free heap after that HTTPS action was 12,276 B.

Physical association and credential events with this image remain to be measured.

### Concurrent heap exhaustion (TLS + web UI)

Per-task heap tracking (diagnostic image, not committed) attributed the 920 B
minimum observed on the Relay after physical credential tests: each keypad event
triggers the open UI's live refresh (`/api/keypad`, `/api/history`, status)
while the event's HTTPS action performs its TLS handshake. Measured peaks:
`http-actions` TLS 17,424 B, `httpd` history page (cJSON tree) 8,572 B,
`tcpip` 9,320 B, `wifi` +5 KB over idle. Corrections:

- `/api/history` page JSON is streamed (`access_history_write_page`, 1 KiB
  chunks); no cJSON tree.
- `access_tls_acquire`/`release`: cloud setup calls and HTTPS actions never
  hold two TLS sessions at once. A persistent MQTTS session is not gated.
- `CONFIG_LWIP_TCP_SND_BUF_DEFAULT=2880` (2*MSS, lwIP minimum): bounds unacked
  outbound data per socket; inbound window and OTA upload are unchanged.

Relay, ESP32, same browser UI open, same synthetic load (action 4 ntfy HTTPS),
`minimum_free_heap` since a fresh boot:

| Scenario | Before | After |
|---|---|---|
| UI reload after boot | 18,504 B | 39,924 B |
| HTTPS action + sequential UI refresh | 7,272 B | 15,964 B |
| HTTPS action + 3 parallel API requests | 676 B | 6,384 B |

Idle free heap returns to about 47.7 KB after TIME_WAIT sockets expire (no leak).
Configuration edits still allocate a 26.6 KB `access_settings_t` candidate and
can fail with "no memory" during a concurrent TLS handshake; this is an open item.
