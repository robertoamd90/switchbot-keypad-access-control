# Manual MQTT Test investigation

Source branch baseline `643e689`. Both development controllers were observed in place through read-only HTTP GETs. No reboot, update, saved-action test, keypad presentation, broker request or output change was initiated in this investigation.

## Physical evidence

The running ELF digests matched the already-built `19fe1b6` OTA artifacts. Both controllers reported validated slot `0x210000`. The branch has later export and UI response allocation work. The native manual-to-MQTT path is identical to the running code.

| Readback | Relay AC X2 | SuperMini |
| --- | --- | --- |
| Target / ELF prefix | ESP32 / `fb5fc42cd86a` | ESP32-C3 / `42133728481a` |
| Build / boot uptime | `19fe1b6` / 19,095 s | `19fe1b6` / 11,035 s |
| Access revision / broker status | 96 / up | 287 / not configured |
| Queued / submitted unconfirmed / dropped | 16 / 7 / 9 | 0 / 0 / 0 |
| Free / largest / boot minimum 8-bit heap | 49,024 / 40,960 / 18,244 B | 61,356 / 49,152 / 39,384 B |

Neither reported an access storage fault, executor fault or update in progress. The earlier **9 queued, 2 submitted, 7 dropped** observation came from the maintainer. The later readback included 11 manual tests and five credential events that queued the same saved action, ID 6, in the current boot. Credential event 30 was the latest published event and status marked it `submitted_unconfirmed`.

The live console held exactly nine `Optional MQTT notification dropped` records. The worker emits that message only after dequeue. Each record correlated to a different manual action-6 test by monotonic time, within 0–1 ms of its recorded reception. Matching event sequences were 8, 10–15, 24 and 25. Tests 24 and 25 were roughly 75 seconds apart. No console drop matched the five credential events. These are timestamp correlations. The console logs the worker's dequeue-time sample, so this does not bound the duration of a failed SDK call. It does rule against two-second expiration at initial dequeue for these nine matches. The firmware does not label the reason for each worker rejection.

The same-boot history entry `MQTT queued` means the executor's provider returned success from its zero-wait queue send. It is an immutable record of that stage, so the worker can later reject the publication while that entry continues to say queued. Submitted means the MQTT client accepted the QoS 0 call. The maintainer's physical observation remains the evidence that Tasmota acted on the keypad-triggered command. The idle SuperMini has no broker configured and supplies no hardware comparison for this race.

## Production path and rejection points

1. **Manual Test.** The HTTP write route checks authorization and same-origin request constraints. `access_manager_test_action()` requires exactly a saved action ID, current revision and explicit confirmation. It takes `app.edits` without waiting, preallocates reply and plan, then takes `app.mutex`. It rechecks revision, action existence, disabled state, runtime faults and update state. It creates a one-action plan, uses the current monotonic time, calls the real executor and only then gives `app.mutex` followed by `app.edits`. History receives the executor outcome.
2. **Keypad.** Verified Touch input enters the local event queue. `process()` rejects stale inputs and mismatched ingress revision and uses the binding and native policy to construct the plan. It holds `app.mutex` through executor submission and forwards the original input receipt time. The binding-change path may briefly take `app.edits` without waiting and gives it before plan execution. Ordinary established keypad events do not hold `app.edits` at MQTT enqueue. The executor processes GPIO before MQTT and does not wait for broker work.
3. **Enqueue.** Both origins run the same `enqueue_mqtt()`. It rejects an unavailable queue, invalid action reference, revision mismatch, broker status other than UP or full 16-entry queue. These failures record immediate dropped outcome 4 in history. A successful zero-wait send records outcome 3 and increments queued. Compact entries contain event ID, action reference, original age and revision.
4. **Dequeue.** `mqtt_worker()` checks cached STA reachability, broker status, revision and monotonic age (maximum 2,000 ms, including rejection on clock regression). The existing `app.edits` gate takes the mutex with zero wait. A busy gate drops the already-dequeued entry. Inside the gate, the compact queue verifies live settings revision, reference bounds, MQTT kind and enabled state, then borrows the strings from that protected revision.
5. **Publish.** `mqtt_publish()` requires initialized runtime, a zero-wait acquisition of `s_op_mutex`, an UP client, and a final live STA/revision/age guard. It sends QoS 0, retain false through the synchronous SDK API. A disconnect can occur after the guard. The pinned SDK takes its internal client lock and can return a negative value on disconnect, packet assembly failure or transport failure. It does not outbox this QoS 0 call for replay. SKAC's age gate is an admission deadline, and does not cancel an in-flight SDK call. The worker releases the publish gates before acquiring `app.mutex` to update the counters. A worker discard uses the same fixed console message at every rejection point.

Primary source locations are `components/web_manager/web_manager.c` (routing), `components/access_manager/access_manager.c` (`access_manager_test_action`, `process`, `enqueue_mqtt`, `mqtt_worker`), `components/skac_executor/skac_executor.c` (`skac_executor_submit`), and `components/mqtt_manager/mqtt_manager.c` (`mqtt_publish`).
