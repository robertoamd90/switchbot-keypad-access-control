Current correction: the stored rule bound is 132 (128 credentials plus four source-scoped Lock assignments), with the action plan still bounded at 128. Disabled shared actions are omitted; a selector with no active action denies. These library bounds require native memory/storage validation; host sizes are not a hardware-capacity claim.

# Local access policy core

Current native composition is implemented in access_manager (ADR-025); see IMPLEMENTATION_STATUS.md for actual evidence. The strict public policy API still rejects LIMITED_NATIVE, while the private native entry point explicitly retains limited manufacturer verification without claiming AUTHENTICATED_FRESH. Native GPIO and separately queued MQTT providers are integrated; physical relay/timing/outage acceptance remains pending. This document's pure-core/provider semantics remain relevant.


Status: independently implemented, host-tested and compiled for both initial SoCs; not connected to keypad events or physical outputs. This advances the synthetic M4/M5 work allowed by ROADMAP.md; M3's protocol production gate is unchanged. No cryptographic or hardware compatibility claim follows.

## Ownership and event boundary

`skac_access` is pure C with fixed caller-owned memory, one task owner and no allocation, I/O, network calls, output writes or storage. The public normalized event contains application identifiers and times but no validation boolean. Evaluation accepts an opaque internal verification envelope; only the future protocol security boundary may construct production envelopes. The private header is used by host synthetic tests. No production adapter currently exists or is approved to issue `AUTHENTICATED_FRESH` evidence. Unverified, rejected and limited-native (including the currently researched short-tag/nonce-reuse scheme) evidence denies with zero actions.

An opaque C type is an architectural boundary, not a cryptographic capability or protection against hostile privileged firmware. Evidence must actually be demonstrated at the verifier; setting a private enum does not establish authenticity. No REST/MQTT/UI route may construct envelopes or inject verification verdicts. Future integration needs a reviewed verifier interface and actual protocol/crypto tests.

One core instance binds a boot ID, internal keypad ID and monotonically advancing pairing generation. Registry keys include keypad, pairing generation, method and device-provided reference. Reference zero is permitted; no wire format/width/stability is asserted by these application fields. Credential ID is internal; optional person ID and label do not authorize independently. Reset/rebind clears every rule/credential mapping and advances generation; old generations cannot be reapplied. Slot reuse within an unchanged pairing still requires protocol evidence and conservative lifecycle handling.

## Configuration and decisions

The policy is copied into the core only after complete validation and expected-revision checking. Invalid edits leave state unchanged. Fixed limits: 128 credentials, 32 actions, 32 rules, four action references per rule and eight logical outputs. Names/labels initially use bounded printable ASCII. Policy is RAM-only in this increment; persistence, learning and admin integration remain unimplemented.

Rules select one credential ID or a distinct Lock event. Explicit enabled Lock rules use credential ID zero; Lock carrying credential fields is malformed. Actions reference logical output indices with pulse/state mode checks, or a provider-owned MQTT reference; no GPIO numbers, MQTT payloads or secrets are in the planner. MQTT provider registration must be cross-validated by future application configuration; an index is not broker delivery or authorization by itself.

A policy with GPIO outputs must bind a nonzero hardware generation. Plans carry both policy revision and hardware generation. Future executor/application integration must reject stale plans after either changes and validate policy/output metadata together; this module alone does not implement that cross-component transaction. Hardware reordering must never silently remap an old action.

Zero-initialized plans deny. Each evaluation overwrites the entire old output plan. Invalid identity/method/session metadata, wrong boot/device/generation, unverified evidence, duplicate/out-of-order internal sequence and backward local monotonic time deny with zero actions. Internally verified events are consumed even when the credential is unknown/disabled or has no matching rule. Enabling a credential or changing policy cannot replay an earlier denied event. These internal ingress high-water marks are not wire replay protection; the verifier owns actual freshness/session authentication, and the dispatcher must assign local IDs/times.

## Ordering and conflicts

Match enabled rules, sort ascending priority then stable rule ID, preserve configured action order within each rule. Any two enabled rules that can match the same event may not address the same GPIO output, even with identical operations. A single rule cannot repeat an action or address one output twice. This intentionally conservative restriction prevents ambiguous double pulses/state commands; different credentials can independently use the same output. MQTT actions may repeat across distinct matched rules as explicitly configured. Maximum plan size is 32×4 actions; no side effects occur during planning.

On the tested AppleClang ABI, state is 12896 bytes and maximum plan 2096 bytes. Allocate the core in static/owned storage, not a small firmware task stack. These are type-size observations, not measured ESP32 heap/task/latency margins. Embedded placement, dispatcher, queues, action provider registration, history, persistence and learning still need implementation and validation.

## Validation

`tests/host/test_access.c` covers all supported evidence classes, wrong boot/device/pairing, method separation, zero reference, unknown/disabled/no-rule outcomes, replay after policy changes, reset invalidation, malformed/duplicate/conflicting policies, unchanged state on failed apply, explicit Lock semantics, priority tie ordering, hardware generation and the maximum 128-action plan. Test envelopes are independently authored synthetic data, not copied protocol fixtures or proof of authentication. See IMPLEMENTATION_STATUS.md for current command/build/CI results.
