Current correction: disabled outputs are not initialized or activated. Executor preflight denies plans targeting a disabled physical output before any GPIO or MQTT effects; native policy filtering may retain unrelated enabled actions. Disable/delete requires safe inactive transition and GPIO release by the native owner. Existing zero flag bytes retain enabled behavior in the hardware codec.

# Local action execution

Current native composition is implemented in access_manager (ADR-025); see IMPLEMENTATION_STATUS.md for actual evidence. The strict public policy API still rejects LIMITED_NATIVE, while the private native entry point explicitly retains limited manufacturer verification without claiming AUTHENTICATED_FRESH. Native GPIO and separately queued MQTT providers are integrated; physical relay/timing/outage acceptance remains pending. This document's pure-core/provider semantics remain relevant.


Status: bounded provider-based executor implemented and tested with a synthetic driver; no native GPIO/MQTT provider is installed or invoked at firmware startup. This is not hardware validation or a production access path. M3's security gate remains binding.

## Lifecycle and authority

One task owns executor state and provider calls. Initialize exactly once per boot with the same nonzero local boot ID as the planner/dispatcher. Configuration requires disarmed, known-inactive old outputs and no latched fault. Validate full hardware config/capability/module policy before calling a provider. A configured GPIO map needs a nonzero hardware generation and a bounded logical-output writer; providers are trusted internal adapters, never external plan injection APIs.

Each newly configured output is initialized inactive; any provider failure leaves the mapping retained for recovery, marks the level uncertain, latches a fault and keeps the executor disarmed. Arm is explicit and only succeeds when every output is known inactive and configuration is healthy. Reconfiguration must advance policy revision; hardware generation may not decrease and unchanged generation must have identical canonical hardware configuration. Boot ID, consumed event sequence and monotonic high-water marks survive disarm/reconfiguration. Never reinitialize an active executor to change pins or bypass replay tracking.

The generic callback only accepts a logical index and active/inactive value. Future native GPIO provider must own an immutable validated pin map, honor polarity, latch inactive before direction-enable and report errors. Driver success is not proof of physical pin/relay behavior. External bias, board wiring and pre-firmware power/reset states require physical measurement. No such provider or measurements exist yet.

## Admission, ordering and timing

Every plan must allow, contain 1–128 actions and match boot ID, increasing internal event sequence, exact policy revision and hardware generation. Reject backward monotonic time, bad action/mode/reference/output, duplicate same-event GPIO targets and pulse deadline overflow before ANY effect. A denial clears the old report and performs zero provider calls. An admitted event is consumed before effects, including on later provider failure; no implicit retry can reactivate it.

GPIO actions execute first in the planner's relative GPIO order. MQTT enqueue actions then execute in their relative order, after local writes, even if an MQTT action appeared earlier in the plan. Cross-provider completion order cannot be promised for asynchronous network delivery. This concrete two-phase scheduling refines the provisional action-order contract to guarantee that broker absence/backpressure never precedes a required local write. Provider callbacks must be bounded/nonblocking; enqueue means admission to a separately bounded worker, not publish delivery. No executor call may perform networking or await an MQTT acknowledgment.

Pulse duration comes from validated hardware config. The first pulse writes active and records a uint64 monotonic deadline; an active pulse ignores retriggers without extension. State outputs accept explicit active/inactive operations, with unchanged state as a no-op. Different outputs may be active concurrently. No per-pulse sleeping task, heap allocation or unbounded queue exists. The event dispatcher will own bounded ingress; executor admission is synchronous and prevalidates the entire local plan.

The owner must call tick periodically, including while faulted/disarmed, and before draining new input work. Tick expires pulse levels without blocking; scheduler latency/jitter is determined by the owner's measured tick interval and callback bounds. No physical timing guarantee follows from host fake-clock tests. Tick is not a hardware watchdog; stalled firmware/power loss need external safety and watchdog review. Reboot starts unarmed and does not resume pending actions.

## Provider failures and recovery

A write failure is ambiguous: the physical output might have changed. Mark it uncertain, latch a fault, disarm and skip later GPIO actions. Immediately attempt safe inactive shutdown of all active/uncertain outputs, then continue the independent notification enqueue phase. Already executed physical effects cannot be rolled back. Reports retain each action's applied/ignored/failed/skipped/queued/dropped outcome and fault state.

Ticks continue bounded inactive retries (at most one call per output per tick). A later successful inactive write removes uncertainty but does not clear the fault or re-arm. Explicit fault acknowledgment is possible only after all outputs are known inactive and the executor is disarmed. The future admin facade must authorize that operation; there is no exposed endpoint now. A notification drop never faults or cancels successful GPIO work.

## Evidence and remaining integration

Host fake-driver tests cover local-before-MQTT ordering with broker unavailable, pulse deadlines/retrigger, state output independence, duplicate plans, stale revision/hardware/boot, complete admission before writes, overflow/backward clock, unsafe/repeated-generation reconfiguration, failed initialization, ambiguous actuation errors, immediate shutdown, failed pulse expiry, bounded recovery and latched acknowledgment. No relay or broker was used.

Still required: native safe GPIO handle lifecycle; actual bounded MQTT worker; dispatcher/owner task and queue limits; atomic durable hardware/policy configuration; startup/maintenance/OTA integration; authenticated config/reset/fault endpoints; access history; measured GPIO waveforms/jitter/outages/power cuts. Current firmware startup does not create or arm an executor.
