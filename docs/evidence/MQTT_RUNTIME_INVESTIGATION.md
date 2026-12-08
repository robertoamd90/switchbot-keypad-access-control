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

## Pre-fix reproduction and target differences

The ASan/UBSan [reproducer](../../tests/host/repro_mqtt_manual_edit_gate.py) runs the production manual handler, executor, enqueue function, full worker and both publication gates against pthread mutexes, a deterministic one-entry test queue and an MQTT SDK stub. It forces the worker to finish its publish attempt while the handler is still inside queue send. The keypad case supplies a prevalidated plan and holds only the local mutex, as the established keypad path does. No radio, HTTP, broker or GPIO behavior is simulated as physical evidence.

The investigation first ran the reproducer against branch baseline `643e689` and pre-compaction revision `ad6f80c`. Both versions produced the following results.

| Forced schedule or failure | Queued | Submitted | Dropped | Edit gate busy | SDK calls |
| --- | ---: | ---: | ---: | ---: | ---: |
| Manual, worker runs before handler releases edits | 1 | 0 | 1 | 1 | 0 |
| Manual, worker runs after handler releases edits | 1 | 1 | 0 | 0 | 1 |
| Established keypad plan, worker runs before local mutex release | 1 | 1 | 0 | 0 | 1 |
| Manual, revision changes after enqueue | 1 | 0 | 1 | 0 | 0 |
| Manual, age reaches 2,001 ms before dequeue | 1 | 0 | 1 | 0 | 0 |
| Manual, MQTT operation mutex busy | 1 | 0 | 1 | 0 | 0 |

Both revisions produced the same table. The first schedule proves that an otherwise valid manual publication can drop at the edit gate before the SDK is called. The handler and history still report queued. The pre-compaction revision `ad6f80c` copied topic and payload, but used the same zero-wait gate. The manual handler has held the gate across submit since its addition in `f43e332`. Compaction makes the reference lookup explicit and keeps the edit lease necessary for string lifetime. The reproduced mechanism predates compaction. There is no matched physical pre-compaction run to establish a change in frequency.

The HTTP server inherits ESP-IDF priority 5 and no affinity. The local worker is priority 6 and the MQTT worker priority 3, both created without pinning. Both SDK configurations use preemption and a 100 Hz tick. The classic ESP32 has two FreeRTOS cores, allowing the MQTT worker to wake on the other core during queue send even with a runnable higher-priority HTTP handler. On single-core C3, priority 3 cannot preempt a runnable priority-5 handler by itself. A blocking call in the handler would permit scheduling, but no normal blocking point follows its enqueue before it gives the edit mutex. The host interleaving proves a possible ordering. Its frequency on either chip remains unmeasured.

The existing `manual_action` test replaces enqueue with an immediate accept/reject provider. The `mqtt_publish_gate` test exercises busy locks and final guard rejection. `access_startup_faults` checks matching revision and that a live publication excludes an opposing edit. All three passed during the investigation. The forced interleaving joined the production handler and worker paths that those tests exercised separately.

Other paths remain viable explanations for individual historical failures. Worker age at initial dequeue is constrained by the 0–1 ms correlation, but revision mismatch, an unrelated edit, lost STA or broker status, a busy MQTT operation mutex, readiness change or an SDK error share the same console message. The observed recovery through keypad use and recurring near-instant manual drops are consistent with the self-contention race. They do not prove that every physical drop used that branch.

## Correction

For a validated MQTT-only Manual Test, the handler releases its edit lease **before** calling the executor and keeps `app.mutex` through submission and report materialization. At that point the handler has already copied the saved action, plan and history data. The normal cleanup releases the edit lease only if the handler still owns it. The GPIO path retains both locks through submission.

Configuration activation and binding changes that mutate the live action table need `app.mutex` as well as the edit gate. Keeping the local mutex through submission therefore preserves the validated profile and executor state. A real competing edit can take `app.edits` first and either cause a conservative busy drop or change the revision before publish. The worker must still require the matching active revision and hold the edit gate through synchronous MQTT publication so its strings remain valid. The worker never holds the local mutex during broker I/O. Giving edits after executor return merely shrinks the vulnerable window because the worker may already have run inside queue send.

Avoid dropping the worker gate or moving SDK publication into the HTTP handler. The former loses serialization with revocation and can invalidate borrowed strings. The latter can block HTTP and local execution if performed while holding the executor mutex. Delaying or retrying gate acquisition in the worker would affect all queued publications, can extend contention and would require preserving the original deadline. Deferring the manual enqueue until after both locks requires a separate handoff and revision-safe re-admission. Early release only for the already validated MQTT plan needs neither queue changes nor new memory. Keep the original two-second age, revision guard, QoS 0, non-retained publish and immediate drop on offline or other admission failure. The system keeps no retry backlog. A full broker disconnect/reconnect between observations is outside the present status checks.

The worker can now reach the SDK in the forced early schedule while the manual handler still holds its local mutex. The manual reply and immutable history continue to record the enqueue result. Submission to the MQTT library continues to mean unconfirmed delivery. GPIO tests exercise their original lock scope, and error-path tests check ownership after rejection and allocation failure. Only host interleavings were exercised for this change.

CTest registers the forced schedules as `mqtt_manual_edit_gate`. The current handler submits once whether the worker runs before or after it returns. A revision change or compaction after action deletion rejects the older publication while the worker is pending. Expiration, a disconnected broker and a busy MQTT operation mutex also reject without calling the SDK. With the optional revision argument `228a8e2`, the same regression is expected to fail in the first schedule because the old handler keeps the edit lease across enqueue.

```sh
ctest --test-dir build/host -R '^(mqtt_manual_edit_gate|manual_action|mqtt_publish_gate|executor)$' --output-on-failure
python3 tests/host/repro_mqtt_manual_edit_gate.py 228a8e2
```

If device evidence is needed, split the worker's generic drop into a bounded reason code and event sequence at existing decision points. Use distinct codes for busy edit gate, stale revision, expired event, invalid action reference, offline/unready client, busy MQTT operation mutex and negative SDK result. Keep enqueue-side failures distinct from dequeue failures. Record only nonsecret context such as age, revision and boot/sequence, with no topic, payload or broker credentials. Read-only diagnostics cannot recover past reason codes from the existing firmware.
