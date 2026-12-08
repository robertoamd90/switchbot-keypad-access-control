# Validation strategy and execution record

Current ordering and acceptance: ROADMAP.md (the historical recovery order is in history/V1_RECOVERY_PLAN.md). Advanced auth/TLS/secure-storage cases below apply only to retained optional components, not AP/web prerequisites. Existing physical safety/verification tests remain relevant. No firmware tests/builds were run for the documentation recovery.

Phase 0 had no firmware. Subsequent platform host tests and ESP32/C3 builds are recorded in history/IMPLEMENTATION_LOG.md. Actual crypto/backend, protocol synthetic, internal authentication and authorized C3 AP/web/Wi-Fi/provisioning/event observations have run; see current history/IMPLEMENTATION_LOG.md for exact scope. Multi-keypad physical acceptance and GPIO/relay operation remain unvalidated. Reference test source inspection and upstream-reported results must not be presented as this project's passing tests.

## Layered plan

| Layer | Required cases | Evidence |
| --- | --- | --- |
| Host unit | Schema/bounds/migrations, registry identity generations, rules/order/admission, GPIO capability policy | Deterministic tests with rejection/no-action assertions; fail malformed numeric/string inputs |
| Synthetic events | Supported/unsupported methods, unknown/disabled refs, duplicate IDs, overflow/stale config | Independent synthetic fixtures with ownership/license record and dummy sinks |
| Protocol parser | Length/truncation, wrong role/device/slot/key, malformed fields, incomplete/reordered messages | Authorized independent fixtures and fuzzing with bounded memory/time |
| Crypto primitives | Public known-answer vectors, bad tags/ciphertext/key/nonce, backend error cleanup | Actual selected backend; session crypto doubles clearly separated |
| Sessions/replay | Duplicate/reorder, stale generation, reconnect/reboot, counter wrap, timeout, rate limits | State tests plus physical observations; no false exactly-once/replay guarantees |
| Rules/output | Multiple rules/actions, concurrency, pulses/retrigger/deadline/jitter, queue full/failure | Fake clock/provider tests and physical isolated-load measurements |
| Multi-target build | ESP32/C3 initially; locked dependency and partition profiles | Exact SDK/toolchain/source SHA, commands, build size and outputs |
| Integration/UI | Admin auth/ownership, secret redaction, origin/CSRF, escaping, learning, restore/reset | API/browser regression and redacted evidence |
| Failure/offline | HA, broker, internet, AP/router, web clients unavailable individually and together | Real keypad/local GPIO timing and counters under concurrent load |
| Persistence/power | Cut writes/migration/restore/provisioning, corruption/full NVS, reboot | Recovery state, no guessed pins, no lost auth boundary or accidental actuation |
| OTA | Wrong target/layout, invalid signature, interrupted transfer, bad boot and rollback/config compatibility | Isolated-device recovery evidence and image metadata |
| Stability | RF/network churn, SSE/MQTT flood, bounded logs/history, flash wear | At least proposed 72h per initial target; heap/task/latency/loss records |

Keep all real captures/secrets outside Git, synthetic fixtures inside only after provenance review. Use non-production devices and isolated outputs. Pin inputs and record exact model/revision/keypad firmware/wiring. Compilation does not prove hardware compatibility; simulation does not prove protocol compatibility; pairing does not prove cryptographic security; relay activation does not prove safe access control.

## Performance and retention acceptance

API_CONTRACTS.md has provisional resource/deadline hypotheses. Measure verification, session completion, dispatch, action queue and actual pin transition separately so a short scheduling interval cannot hide an unbounded handshake. Stress network/UI/storage independently of the local path. Record worst-case/percentile latencies with test conditions; document supported bounds before making product claims. History retention/wear budgets require record size, peak event rate, batch policy, erase cycles and power-loss allowance; no persistent ring claim without measurements.

## Phase 0 checks

The bootstrap verification must check required file presence, local Markdown links, mandatory acknowledgement, pin length/cross-document consistency, standard LICENSE integrity, whitespace, repository-local identity, staged contents and obvious credential/generated-file exclusions. After pushing verify remote main SHA, private visibility and independent repository metadata. Results and limitations are recorded in history/PHASE0_REPORT.md. No test suite was added merely to mirror this documentation.

## Implementation change evidence template

Record objective and acceptance criteria; source/SDK/dependency commits; host commands/results; build commands/results; hardware setup and firmware; negative no-action cases; measured memory/timing; failures/limitations; provenance review; updated docs. Write NOT RUN when not executed, never PASS from expectation or upstream reports. Any unresolved failure must be addressed or clearly scoped before acceptance.

Protected-owner tests use synthetic protection/atomic storage, checking every truncated length and changed byte, valid-CRC invalid schema/KDF/generation fields, zero secret fields, protection loss, stale CAS, pre/post-commit faults and readback mismatch. They do not prove NVS power-loss behavior or encryption. Native compile/link and hardware execution must be reported separately. See history/PROTECTED_STORAGE.md for remaining physical cases.

Owner/admin coordination tests assert revocation before the first backend write, stale/read/missing/expired grant rejection with no writes, candidate wiping, late worker rejection with completion-owned reservation, pre/post-commit failures, post-write protection loss/readback corruption, CAS conflict, explicit reload and closed missing/corrupt/unprotected recovery without rate-limit reset. Worker completions and storage are synthetic; actual KDF tests remain separate.

Native auth-worker control-flow tests build the actual adapter against a minimal pthread queue/task shim, use real PSA KDFs and feed current/stale completions into the real auth core. The shim deliberately retains queue bytes to check explicit consumption cleanup. It is not a FreeRTOS scheduler/hardware test. Static creation failures, queue faults, single-slot admission and malformed completion IDs are exercised independently of actual KDF vector/state tests; native timing/stack/crypto contention remain unvalidated.

## V1-A actual lab scope

14 host tests and both native builds pass; read current results in history/IMPLEMENTATION_LOG.md. The authorized C3 SuperMini was cleaned/reflashed without a retained backup; serial boot confirms SoftAP/DHCP and successful HTTP start. Old BBB NVS initially produced a correctly closed auth error, resolved by the explicitly authorized full erase, not an automatic firmware reset. No Mac network changes were made. Live browser/admin/STA/reboot/recovery, Touch and GPIO tests remain unrun; startup logs alone do not prove them.

ADR-021 regression: optional/default-off auth, password-confirmation rejection, real UTF-8 Basic login, enabled/disabled persistence across two real software reboots and test-account cleanup passed on the C3. Browser tests independently verified both confirmation/reveal controls, no request on mismatch, disable-after-mismatch and 390px layout. Browser backend was mocked; native device HTTP used loopback rather than changing the Mac network. Initial monitor-induced reset invalidated an earlier run; controlled collection fixed the harness and produced passing software-reset stages. Normal firmware was installed afterward with lab code off.


## BBB UX / guided association regression checklist (ADR-023)

Check Wi-Fi opens first, automatic scan yields selectable SSIDs/RSSI, duplicates are collapsed and strongest signal appears first. Selecting a result fills the exact SSID without typing. Empty/busy/failing scans show feedback and re-enable Scan. Hidden SSID entry remains available. Confirm saved passwords are omitted when unchanged, open-network choice is explicit and BBB handoff shows the LAN link. Check AP fields/control, password confirmation and sole-channel stop rejection.

Check independent tabs/status/cards, system/light/dark appearance and 390px mobile width. Optional administration stays off initially; enable/mismatch/reveal/disable retain prior behavior. In Keypad, Add opens Account only; login clears the entered password, then named account-matched nearby devices show family/model and MAC. Select without typing a MAC, observe actual progress/error, and require a recognized event before Finish. Cancel/Finish clear the account session; ten-minute idle expiry does not affect local pairing. Use public synthetic fixture data for browser/HTTP/schema tests and an authorized named Touch for actual account/BLE acceptance. No actual secrets/screenshots/captures enter Git; native scan diagnostics record only count/PASS.

Multi-keypad acceptance must exercise identical method/reference on separate devices, enhanced IDs deliberately sharing an action, isolated per-peer authentication failure/retry, Lock source scope, re-pair one device preserving others, NVS migration/corruption, interleaved physical events and pairing/reconnect under Wi-Fi loss. Synthetic tests and one-device migration are not proof of simultaneous two-device operation.

Current integrated prototype results are recorded at the top of history/IMPLEMENTATION_LOG.md: 35 sanitizer cases, both native targets, exact-HTML UI/concurrency/highlight checks, C3 persistence/redaction/restore/SSE and real OTA invalid-image/fallback/confirmation tests. Remaining physical relay/PIN/NFC/Lock/multi-device/outage/power/stability and full-profile memory scenarios are explicit open acceptance, not passing claims. The browser installer was served/tested only on localhost; no USB erase/flash or public distribution was attempted.

## Reproducible embedded browser regression

Run `node tests/browser/lifecycle.mjs` with Node.js 22+, Python 3 and Chrome (`CHROME_BIN` overrides its path). The actual embedded HTML runs against loopback-only public synthetic APIs in a temporary headless profile. It checks streamed state, stable credential rows/unsaved forms, history pagination/outcomes, template drafts, disabled-action requests, MQTT submission feedback and mobile layouts. It makes no controller, USB-flash or system-network changes. See tests/browser/README.md. Backend correctness and physical behavior require their separate suites.
