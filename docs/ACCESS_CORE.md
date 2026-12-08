# Local access policy core

Current native composition is implemented in access_manager (ADR-025); see IMPLEMENTATION_STATUS.md for actual evidence. The strict public policy API still rejects LIMITED_NATIVE, while the private native entry point explicitly retains limited manufacturer verification without claiming AUTHENTICATED_FRESH. Native GPIO and separately queued MQTT providers are integrated; physical relay/timing/outage acceptance remains pending. This document's pure-core/provider semantics remain relevant.


Current bounds and native memory are defined by ADR-029; this pure core is integrated with native access handling. Host tests prove synthetic policy behavior, while physical relay/outage acceptance remains pending.

## Ownership and event boundary

`skac_access` is pure C with fixed caller-owned memory, one task owner and no allocation, I/O, network calls, output writes or storage. The public normalized event contains application identifiers and times but no validation boolean. Evaluation accepts an opaque internal verification envelope; only the internal protocol boundary constructs native envelopes. The private header is used by host synthetic tests. No production adapter currently exists or is approved to issue `AUTHENTICATED_FRESH` evidence. The strict public entry rejects unverified/rejected/limited-native evidence. The separate private native entry admits supported verification as LIMITED_NATIVE without promoting it to AUTHENTICATED_FRESH.

An opaque C type is an architectural boundary, not a cryptographic capability or protection against hostile privileged firmware. Evidence must actually be demonstrated at the verifier; setting a private enum does not establish authenticity. No REST/MQTT/UI route may construct envelopes or inject verification verdicts. The native interface and protocol/crypto tests remain separate from physical deployment assurance.

One core instance binds a boot ID, internal keypad ID and monotonically advancing pairing generation. Registry keys include keypad, pairing generation, method and device-provided reference. Reference zero is permitted; no wire format/width/stability is asserted by these application fields. Credential ID is internal; optional person ID and label do not authorize independently. Per-device rebind advances generation and clears only that source's mappings; the legacy whole-core reset clears all mappings. Old generations cannot be reapplied. Slot reuse within an unchanged pairing still requires protocol evidence and conservative lifecycle handling.

## Configuration and decisions

The policy is copied into the core only after complete validation and expected-revision checking. Invalid edits leave state unchanged. Limits: C3 64 credentials/68 rules; ESP32/default host 128 credentials/132 rules; both 32 shared actions, four action references per rule and eight logical outputs. Names accept bounded printable UTF-8. The native facade persists the versioned profile; live observations are a separate 32-entry oldest-eviction cache.

Rules select one credential ID or a distinct Lock event. Explicit enabled Lock rules use credential ID zero; Lock carrying credential fields is malformed. Actions internally reference logical output indices (named in the API), with ON/OFF/Toggle/Pulse and per-action pulse duration, or a provider-owned MQTT reference; no GPIO numbers, MQTT payloads or secrets are in the planner. MQTT provider references are cross-validated by native application configuration; an index is not broker delivery or authorization by itself.

A policy with GPIO outputs must bind a nonzero hardware generation. Plans carry both policy revision and hardware generation. The native executor/application rejects stale plans after either changes and validates policy/output metadata together; the pure core alone does not perform persistence or GPIO transactions. Hardware reordering must never silently remap an old action.

Zero-initialized plans deny. Each evaluation overwrites the entire old output plan. Invalid identity/method/session metadata, wrong boot/device/generation, unverified evidence, duplicate/out-of-order internal sequence and backward local monotonic time deny with zero actions. Internally verified events are consumed even when the credential is unknown/disabled or has no matching rule. Enabling a credential or changing policy cannot replay an earlier denied event. These internal ingress high-water marks are not wire replay protection; the verifier owns actual freshness/session authentication, and the dispatcher must assign local IDs/times.

## Ordering and conflicts

Match enabled rules, sort ascending priority then stable rule ID, preserve configured action order within each rule. A rule cannot repeat the same action ID. Different ordered actions may address the same output, within one rule or across matching rules. The executor applies them in plan order: Pulse starts/restarts its deadline; ON/OFF/Toggle cancel an older pulse. This supersedes the former same-output conflict restriction under ADR-032. MQTT actions may repeat across distinct matched rules as explicitly configured. The maximum plan remains 128 actions, independent of stored rule count. Validation bounds the sum per enabled selector. Disabled shared actions are omitted; no active action means denial. Native filtering removes disabled-output operations while retaining unrelated enabled actions. No side effects occur during planning.

Current measured C3 types: core 9992 bytes, settings 17368, maximum plan 2096 and executor 560. These are type sizes; the latest baseline heap sample is in history/IMPLEMENTATION_LOG.md. Allocate core/settings in owned storage, never small task-stack temporaries. ESP32/default-host capacity is larger and needs its own native load validation.

## Validation

`tests/host/test_access.c` covers all supported evidence classes, wrong boot/device/pairing, method separation, zero reference, unknown/disabled/no-rule outcomes, replay after policy changes, reset invalidation, malformed/duplicate/conflicting policies, unchanged state on failed apply, explicit Lock semantics, priority tie ordering, hardware generation and the maximum 128-action plan. Test envelopes are independently authored synthetic data, not copied protocol fixtures or proof of authentication. See IMPLEMENTATION_STATUS.md for current command/build/CI results.

Reference reuse within an unchanged pairing remains a device lifecycle limitation. Suspend that keypad before changing credentials on it, check every local mapping afterwards and only then resume it (suspension keeps mappings unchanged and does not solve reuse by itself); local event sequence and the two-second original-receipt admission budget do not prove manufacturer replay protection.
