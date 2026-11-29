# Local action execution

The existing access planner and executor own local output actions. Protocol code emits normalized events and never drives GPIO or MQTT directly. Strict public admission remains unchanged; the private native facade retains its documented LIMITED_NATIVE policy without relabelling verification. See [IMPLEMENTATION_STATUS.md](IMPLEMENTATION_STATUS.md) for current evidence and limits.

## Physical and action configuration

The schema-4 board template describes board exposure, reservations and optional LED/button roles only (ADR-033). Installation outputs `{name,gpio,active_low,enabled}` are configured separately on the Outputs page; they have no operating mode or pulse duration. ON/OFF are logical states; the executor applies each output's polarity. Actions reference an output by name and own ON, OFF, TOGGLE, PULSE duration (1–60000 ms) or MQTT behavior. Multiple ordered actions may use the same output.

## Configuration lifecycle

One task owns executor state/provider calls. Initial configuration validates the whole board and starts disarmed, with each enabled output initialized inactive. `skac_executor_reconfigure` validates before effects and requires an advancing policy revision plus monotonic hardware generation. A same-generation hardware change rejects.

Output identity matches exact names first, then unmatched names by unchanged GPIO. State and pulse deadline survive only when the matched output keeps the same GPIO, polarity and enabled state. Changed or removed enabled outputs are commanded inactive with the old map before switching maps; changed/new enabled outputs initialize inactive with the new map. Disabled outputs are not initialized. Unaffected outputs keep state/deadlines across unrelated edits and reorder/rename where identity rules allow. Event sequence/monotonic high-water marks are never reset. A healthy armed executor remains armed after a successful reconfiguration.

If an old-map or new-map provider call fails, latch a fault and disarm conservatively. Before switching, failure retains the old map; after switching, failure retains the new map. In either case attempt to make active/uncertain outputs inactive using the map currently installed, including preserved outputs. A successful retry does not clear the fault or re-arm. Explicit acknowledgment requires disarmed, known-inactive outputs.

The native provider uses the current validated map and polarity, latches inactive before enabling drive, and releases GPIO ownership only after old-map shutdown. Provider success means the driver accepted a command, not that a relay moved. Electrical behavior before firmware startup needs external safeguards and hardware evidence.

## Admission and execution order

Prevalidate the complete plan before effects: allow decision, bounded action count, current boot/revision/hardware generation, fresh increasing event sequence, non-regressing monotonic time, valid enabled actions/outputs, valid per-action pulse durations/references and deadline arithmetic. A rejected plan has no provider effects. Accepted event identity is consumed before effects; there is no implicit retry.

Execute GPIO actions in plan order, then enqueue MQTT actions in their plan order. This keeps optional broker backpressure out of local access. Repeated commands to one output are valid and execute sequentially; the last command determines the resulting state.

PULSE sets ON and starts/restarts that action's deadline, even if the output is already ON. ON and OFF always cancel a prior pulse timer, including when the level is already at the requested state. TOGGLE first expires a pulse whose deadline is due, then inverts the resulting logical state; it also cancels any older timer. Disabled actions/outputs and executor faults do not actuate. MQTT is optional, non-retained QoS 0; queued/submitted is not broker receipt or exactly-once delivery.

The owner ticks deadlines periodically while armed, disarmed or faulted. No per-pulse sleep, heap allocation or unbounded queue is needed. Reboot begins disarmed and does not resume actions.

## Manual Test and live status

Manual Test submits a saved action ID with the current configuration revision and explicit confirmation through the same executor. It never saves or runs a draft and observes the same enabled/fault/admission checks. History uses origin `manual_test`, distinct from keypad events.

HTTP/SSE output status is sampled executor logic, including application boot ID/sample time, commanded HIGH/LOW, remaining pulse duration, disabled and fault state. UI orders samples only within the same boot. This is not relay feedback or proof of physical access operation.

## Evidence and remaining limits

Current host/native/browser evidence, limitations and unvalidated physical acceptance are recorded in [IMPLEMENTATION_STATUS.md](IMPLEMENTATION_STATUS.md). Separate real-hardware evidence is still required for wiring/polarity, startup/reset electrical behavior, outage timing, broker outcomes and access-system suitability. No development/test path may activate real access hardware.
