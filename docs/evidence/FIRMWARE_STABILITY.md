# Firmware stability investigation

Base `48c4e4a`. The classic ESP32 Relay AC X2 is the primary target. The C3 SuperMini is the regression reference. Production readiness remains open.

## Local access when MQTT startup fails

The controller starts the local event worker and initializes Touch before allocating the optional MQTT publication queue and worker. If MQTT runtime initialization, queue allocation or task creation fails, MQTT actions are dropped for that boot. Local keypad processing, GPIO actions in the same rule and pulse deadlines continue. A worker allocation failure releases its unused queue. The next boot uses the saved MQTT configuration for a fresh startup attempt. Evidence is synthetic only: host tests `access_startup_faults` (init, queue and task failure injection against the production functions) and `mqtt_configure` (boot init results); full host suite 62/62 and both firmware builds pass. Not exercised on hardware.

## BLE readiness and advertising recovery

Touch creates and starts its one-second expiry timer before starting the NimBLE host task. Host synchronization is the only path to ready, so ready implies completed startup. If GATT registration or timer creation/start fails, the timer is deleted and NimBLE is deinitialized; the host never starts and the firmware is not confirmed. A failed eligible advertisement is recorded, logged once and retried by the same periodic timer while the host is ready. Firmware health, used only for OTA confirmation, is false until that advertisement succeeds, so a transient failure recovers inside the confirmation window while a persistent one leaves the image unconfirmed for rollback. Removing the last association or a host reset clears the pending retry. Session verification, the 15-second session deadline and pairing are unchanged. Evidence is synthetic only: host test `touch_ble_startup` injects NimBLE init, GATT, timer create/start and advertising failures into the production functions; the existing `touch` suite covers tag rejection. Not exercised on hardware.

## MQTT reconnect and failed client start

The optional MQTT output worker reports network transitions to the MQTT manager, which now makes the whole reconnect decision under its existing configuration mutex: it records availability, rechecks runtime status, the existing client, the persisted enabled flag and the current broker settings, and starts the client in the same critical section. A disable or broker replacement that wins the mutex is therefore observed, and one that arrives later replaces the client itself; an obsolete broker can no longer be started from a stale snapshot. Losing the network no longer changes a disabled status. If client initialization or start fails while the station address stays available, the same worker retries at most once every 10 seconds (`MQTT_START_RETRY_MS`), only while there is no client and the status is error; an existing client keeps using the SDK's own reconnect. Publications remain QoS 0 with the existing revision/age checks, and local access does not depend on any of this. Evidence is synthetic only: host test `mqtt_reconnect` interleaves disable and broker replacement before and after the settings read, injects one client start failure and recovers on the same network, and checks the retry rate; five injected regressions, including the former snapshot-then-lock race, all fail it. Not exercised on hardware.

## SwitchBot login account staging

The login worker writes the session and account device list directly into the Touch manager's existing account fields instead of separate heap copies. While `account_loading` is set the worker is their sole owner: logout, a second login, pairing and expiry are rejected or skipped, and readers see `account_ready=false` and `device_count=0`. The mutex is not held during HTTPS. The populated count, readiness and expiry are published under the mutex only after both requests succeed; any failure wipes the session and device table before `account_loading` is cleared. A login start wipes the previously published account, and a worker-creation failure wipes and frees the request. The 32-device limit, certificate validation and response bounds are unchanged.

Memory effect, measured with a counting allocator on the production worker: before, 3,786 B of worker heap per successful login (`touch_cloud_session_t` 1,546 B, live during login TLS; plus 32 × 70 B = 2,240 B device table, live during the device-list request); after, 0 B. These are payload bytes, excluding allocator block overhead; the persistent static storage is unchanged. The effect on largest free block or TLS handshake margin was not measured on hardware. Evidence: host test `touch_login_staging` covers success, login failure, device-list failure, worker-creation failure and rejected concurrent logout/login, with wiping checks; full host suite and both firmware builds pass. Not exercised on hardware.

## GPIO pulse deadline latency under concurrent access (investigation)

Investigation only: production behavior was not changed. The local access worker (`local-access`, priority 6) waits up to `pdMS_TO_TICKS(10)` for an event, which is one tick at `CONFIG_FREERTOS_HZ=100`. It then takes `app.mutex` and calls `skac_executor_tick`. A pulse can therefore end late for two reasons: tick polling, and waiting for another holder of `app.mutex`. HTTP handlers run at priority 5. FreeRTOS gives a released mutex to its highest-priority waiter and applies priority inheritance. So the worker waits for at most the remainder of one foreign critical section, not a queue of them, unless higher-priority system tasks preempt (Wi-Fi, lwIP, BT, unmeasured). NVS persistence and network sends happen outside the mutex.

The diagnostic host test `pulse_latency` (`tests/host/test_pulse_latency.c`) has two parts:

- **Payload timing.** It times the payload of each production critical section in isolation, using the production view, settings, snapshot and executor code with simulated outputs:
  - GET view capture: `access_view_write`, which serializes the profile into 496-byte blocks under the mutex;
  - the dense edit path's candidate copy;
  - the fragmented path's reversible in-place preview: capture, edit, GPIO validation, capture, restore;
  - commit/apply, including `skac_executor_reconfigure`;
  - the executor tick.
- **Concurrency simulation.** A worker on a 10 ms tick, with keypad events at random phases submitting 40 ms PULSE actions, runs alongside two GET readers and one editor. The editor runs the preview, a simulated 20 ms NVS write outside the lock, then commit. The worker gets priority handoff like FreeRTOS. It asserts only behavior, never host timing thresholds:
  - every pulse expires through its own deadline, even while unrelated edits reconfigure the executor;
  - the executor stays healthy and armed;
  - the disabled output is never driven.

  A mutation that drops pulse retention in `skac_executor_reconfigure` fails it.

Host-synthetic results come from an Apple M4 Release build without sanitizers, with 5 s per scenario (`test_pulse_latency 5000`). The suite runs a shorter sanitized variant. These are not native timings. Profiles: `empty` is a 135 B view; `maximum` is a 32,911 B view with 44,975 B of preview images (both ESP32 capacity, `access_settings_t` 26,608 B).

| Payload under `app.mutex` | Empty p50 / max (µs) | Maximum p50 / p95 / max (µs) |
| --- | ---: | ---: |
| GET view capture | 0 / 2 | 72 / 95 / 139 |
| Dense candidate copy | 0 / 1 | 0 / 0 / 1 |
| Fragmented preview | 3 / 66 | 500 / 651 / 836 |
| Commit/apply | 2 / 8 | 193 / 257 / 327 |
| Executor tick | 0 / 1 | 0 / 0 / 1 |

| Scenario (maximum profile) | Pulses | Lateness p50 / p95 / max (ms) | Worker mutex wait p95 / max (ms) |
| --- | ---: | ---: | ---: |
| Idle worker | 93 | 5.6 / 12.2 / 18.4 | 0.0 / 0.0 |
| 2 readers + 1 editor | 94 | 6.3 / 10.7 / 13.9 | 0.4 / 2.2 |
| Same, readers/editor hold +5 ms injected | 87 | 6.0 / 13.9 / 19.7 | 6.3 / 10.2 |
| Same, +20 ms injected | 65 | 11.7 / 19.7 / 21.3 | 26.1 / 30.3 |

Idle lateness spans the expected 0–10 ms tick phase plus macOS sleep jitter. With real payloads, contention adds less than the variation between runs. The injected-hold runs, a stand-in for a slower CPU, show the model: lateness tracks one tick plus the longest single foreign critical section. Without priority handoff (plain pthread mutex), waits stacked across consecutive holders (up to 97 ms with 20 ms holds, sanitized run). That is why the simulation reproduces FreeRTOS ordering.

Device evidence, read-only, on 2026-11-30: no output or action was executed, and no configuration changed.

- Both boards run the `74cf5ee` build: SuperMini C3 at 192.168.10.106 and Relay ESP32 at 192.168.10.115.
- Stored profiles are 237 B and 366 B. Both are below `sizeof(access_settings_t)/2`, so production edits take the fragmented path, but with tiny payloads.
- Largest free blocks were 22,528 B (C3, needs 17,392 B for a dense copy) and 29,696 B (ESP32, needs 26,608 B).

`access_view_write` completes its locked capture before the first chunk is sent, so time to first byte bounds the GET hold. Forty interleaved samples per endpoint:

| Board | `/api/status` TTFB p50 / p95 (ms) | `/api/access/config` TTFB p50 / p95 (ms) |
| --- | ---: | ---: |
| SuperMini C3 | 78.3 / 89.4 | 80.6 / 88.9 |
| Relay ESP32 | 80.4 / 103.7 | 80.7 / 141.4 |

Network latency dominates. With these profiles the capture cost is indistinguishable from the baseline: p50 differences are 2.3 ms and 0.3 ms, within noise. Native hold times for a maximum profile, and native pulse lateness, were not measured. They would need either a configuration change or new instrumentation.

Conclusion: no corrective production change is justified by the current evidence.

- The dominant term is the 10 ms tick, inherent to the worker design. A 1 ms pulse lasts about 1–11 ms; a 1 s pulse ends at most about one tick late.
- The worst measured contention payload, the maximum-profile fragmented preview, is 0.84 ms on the host. It would have to run about 12× slower natively to equal one tick. That ratio is unknown, and this case requires a large profile whose dense copy cannot be allocated.

Recommendations, in order and only if needed:

1. If native evidence is wanted, add debug-build counters for the maximum `app.mutex` hold and the maximum tick lateness, then exercise a maximum synthetic profile on an isolated bench board.
2. Only if those show holds approaching a tick, shorten the fragmented preview's critical section. It must keep its allocation-free rollback property, which exists for fragmented heaps.
3. Only if sub-tick pulse accuracy becomes a product requirement, change the timing source (for example a one-shot timer per deadline). Raising the tick rate affects the whole system and is not recommended for this alone.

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

## Handoff at firmware commit `e6da2c4`

Draft PR #13 targets `feat/touch-beta`. Host regressions passed **59/59** under ASan/UBSan (63.73 s), and the embedded UI lifecycle passed in headless Chrome against the synthetic API. ESP-IDF 6.0.3 built both production targets. The staged source trees matched the checkout and the descriptors matched the built ELFs.

| Target | App bytes | App ELF SHA-256 |
| --- | ---: | --- |
| ESP32 | 1,336,160 | `630861e2625686f99a876952a7030f1029384bb4ae7526fa6a812360e96c5a2c` |
| ESP32-C3 | 1,420,592 | `c291a3e51618bd5759659448ff3ece60f65eb9b741bacfbe9392d58466d2115c` |

The C3 validated the corrected image in slot 0x40000. Before any new event, revision 246 became 247 as expected. The entire application profile matched the expected reconciliation: no stale credential or Lock grants, the current pairing generation, and matching board, outputs and actions. The association identity and generation matched the pre-update values. Five subsequent create/edit/delete cycles with a disabled unassigned MQTT action and an open console passed **15/15 writes**, minimum sampled largest block 29,696 B, ending free/largest 45,584/32,768 B. Existing application settings and association matched after cleanup.

The maintainer separately reports successful functional tests on the Relay AC X2. No per-operation counts or duration accompanied that report. The Relay's boot-lifetime minimum free heap reached **660 B** during the observed post-login workload on `3c3cc63`. The telemetry cannot assign that low-water mark to one specific operation. Peak headroom remains a release concern even with successful requests.

**Resume validation.** Read `/api/system` and compare the running ELF with the table before labeling new measurements. Use `scripts/measure-stability.py http://<controller> --clients 2 --samples 121 --interval 5` for a repeatable read-only comparison. For repeated logins use the local UI, record attempts and failures including recovery; keep credentials on the controller's local setup page. Record BLE scan completion reasons, candidate counts and actual pairing outcomes separately. One physical Touch is shared: coordinate intentional reassociation with the maintainer because changing generation revokes that keypad’s prior mappings. Long-uptime repeatability, dense-profile edit timing, service outages/offline events, physical output behavior and power-loss recovery remain open. Keep real relay actuation and physical configuration export out of unattended runs.
