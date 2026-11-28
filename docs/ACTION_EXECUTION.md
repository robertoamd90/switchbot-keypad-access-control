# Local action execution

Current native composition is implemented in access_manager (ADR-025); see IMPLEMENTATION_STATUS.md for actual evidence. The strict public policy API still rejects LIMITED_NATIVE, while the private native entry point explicitly retains limited manufacturer verification without claiming AUTHENTICATED_FRESH. Native GPIO and separately queued MQTT providers are integrated; physical relay/timing/outage acceptance remains pending. This document's pure-core/provider semantics remain relevant.


Status: integrated native GPIO owner and separately queued optional MQTT provider. Synthetic driver tests and actual configuration/OTA checks exist; physical relay, broker/outage timing and power-cut behavior remain unvalidated. ADR-029 records current capacity and memory.

## Lifecycle and authority

One task owns executor state and provider calls. Initialize exactly once per boot with the same nonzero local boot ID as the planner/dispatcher. Configuration requires disarmed, known-inactive old outputs and no latched fault. Validate full hardware config/capability/module policy before calling a provider. A configured GPIO map needs a nonzero hardware generation and a bounded logical-output writer; providers are trusted internal adapters, never external plan injection APIs.

Each enabled newly configured output is initialized inactive; disabled outputs are not initialized or driven. Disabling/deleting first stops the old output and the native owner releases its GPIO. A disabled output alone does not fault unrelated outputs; any provider failure leaves the mapping retained for recovery, marks the level uncertain, latches a fault and keeps the executor disarmed. Arm is explicit and only succeeds when every output is known inactive and configuration is healthy. Reconfiguration must advance policy revision; hardware generation may not decrease and unchanged generation must have identical canonical hardware configuration. Boot ID, consumed event sequence and monotonic high-water marks survive disarm/reconfiguration. Never reinitialize an active executor to change pins or bypass replay tracking.

The generic callback only accepts a logical index and active/inactive value. The native GPIO provider owns an immutable validated pin map, honor polarity, latch inactive before direction-enable and report errors. Driver success is not proof of physical pin/relay behavior. External bias, board wiring and pre-firmware power/reset states require physical measurement. The provider is implemented; electrical measurements remain pending.

## Admission, ordering and timing

Every plan must allow, contain 1–128 actions and match boot ID, increasing internal event sequence, exact policy revision and hardware generation. Reject backward monotonic time, bad action/mode/reference/output, duplicate same-event GPIO targets and pulse deadline overflow before ANY effect. A denial clears the old report and performs zero provider calls. An admitted event is consumed before effects, including on later provider failure; no implicit retry can reactivate it.

GPIO actions execute first in the planner's relative GPIO order. MQTT enqueue actions then execute in their relative order, after local writes, even if an MQTT action appeared earlier in the plan. Cross-provider completion order cannot be promised for asynchronous network delivery. This concrete two-phase scheduling refines the provisional action-order contract to guarantee that broker absence/backpressure never precedes a required local write. Provider callbacks must be bounded/nonblocking; enqueue means admission to a separately bounded worker, not publish delivery. No executor call may perform networking or await an MQTT acknowledgment.

Pulse duration comes from validated hardware config. The first pulse writes active and records a uint64 monotonic deadline; an active pulse ignores retriggers without extension. State outputs accept explicit active/inactive operations, with unchanged state as a no-op. Different outputs may be active concurrently. No per-pulse sleeping task, heap allocation or unbounded queue exists. The event dispatcher owns a 32-item bounded ingress queue; executor admission is synchronous and prevalidates the entire local plan.

The owner must call tick periodically, including while faulted/disarmed, and before draining new input work. Tick expires pulse levels without blocking; scheduler latency/jitter is determined by the owner's measured tick interval and callback bounds. No physical timing guarantee follows from host fake-clock tests. Tick is not a hardware watchdog; stalled firmware/power loss need external safety and watchdog review. Reboot starts unarmed and does not resume pending actions.

## Provider failures and recovery

A write failure is ambiguous: the physical output might have changed. Mark it uncertain, latch a fault, disarm and skip later GPIO actions. Immediately attempt safe inactive shutdown of all active/uncertain outputs, then continue the independent notification enqueue phase. Already executed physical effects cannot be rolled back. Reports retain each action's applied/ignored/failed/skipped/queued/dropped outcome and fault state.

Ticks continue bounded inactive retries (at most one call per output per tick). A later successful inactive write removes uncertainty but does not clear the fault or re-arm. Explicit fault acknowledgment is possible only after all outputs are known inactive and the executor is disarmed. Any future exposed fault-acknowledgment operation must use the configured administration boundary; there is no fault-clear endpoint now. A notification drop never faults or cancels successful GPIO work.

## Evidence and remaining integration

Host fake-driver tests cover local-before-MQTT ordering with broker unavailable, pulse deadlines/retrigger, state output independence, duplicate plans, stale revision/hardware/boot, complete admission before writes, overflow/backward clock, unsafe/repeated-generation reconfiguration, failed initialization, ambiguous actuation errors, immediate shutdown, failed pulse expiry, bounded recovery and latched acknowledgment. No relay or broker was used.

Native ownership, runtime output/action enable/delete, profile persistence, scoped restore and OTA maintenance are implemented. Admission uses original monotonic receive age (2000 ms), exact configuration revision and existing verifier checks. MQTT uses a separate 16-item publication queue, online-only non-retained QoS 0 and busy/deadline/revision guards; SDK acceptance is submitted-unconfirmed. Network completion is not a two-second delivery guarantee and no exactly-once claim is made.

History snapshots up to four plan IDs and executor outcomes: 0 not run, 1 driver applied, 2 pulse ignored, 3 MQTT queued, 4 MQTT dropped, 5 provider failed, 6 skipped after a fault. The bounded action-name summary is descriptive; immutable IDs/outcomes retain individual results. Driver applied is not measured physical operation; queued is not broker receipt.

Remaining acceptance: isolated relay wiring/polarity/reset waveforms, physical MQTT results, latency/jitter and router/broker/network outages, second-device concurrency, interrupted persistence/OTA and long runs. Physical operations must use separately authorized isolated hardware.
