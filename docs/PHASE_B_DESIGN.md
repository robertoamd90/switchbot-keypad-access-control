# Phase B design — Access Schedules & Conditional Actions

**Status:** Design accepted as the official direction by the maintainer on 2026-12-05 ([ADR-041](DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract)). The functional decisions in section 9 are pending; increments that depend on them wait for the answers.

**Inputs:**
- [ROADMAP](ROADMAP.md) stage 5.
- [ADR-040](DECISIONS.md#adr-040--deterministic-resource-model-and-stabilization-before-phase-b) with its 2026-12-05 closure.
- [ADR-038](DECISIONS.md#adr-038--optional-http-request-actions).
- The two independent action-engine reports: [ACTION_ENGINE_EVOLUTION.md](ACTION_ENGINE_EVOLUTION.md) and the maintainer-supplied review by Astra. Their conclusions are merged here.

**Fixed:**
- Deterministic static memory and declared capacities.
- KISS.
- No heap and no waiting in the local path.
- Unknown, invalid or ambiguous events never drive outputs.

## 1. Scope

Phase B consists of the roadmap items and the engine decisions taken by the maintainer:

1. **Access schedules.** A credential or a keypad's Lock button can be restricted to weekly time windows.
2. **Conditional actions.** Network actions are triggered by the decision outcome of an event, including denials, per keypad.
3. **Notification variables** `${decision}` and `${reason}`.
4. **Engine contract.**
   - Fixed plan and report buffers sized by each caller's contract.
   - No heap in Manual Test.
   - Compact rule records that carry the new fields.
   - Compact observation cache.
   - Stack resizing only from measurement.
5. **Network action time validity.** The deadline is checked after the TLS gate is acquired (section 6).

Out of scope:
- holidays, dates and calendars;
- generic expressions and scripting;
- cloud credential metadata;
- MQTT TLS custom CA (open point R3);
- any Wi-Fi, BLE or IRAM tuning.

## 2. Rule model

Three selectors, all using fixed tables:

| Rule kind | Selector | Fields | Effects |
| --- | --- | --- | --- |
| Credential (existing) | `rule.id == credential_id`, one per credential | enabled, up to 4 action IDs, **schedule** (0 = always) | Any action kind, only on `ALLOW` |
| Lock (existing) | one per keypad slot, ID derived from the slot | Same as credential | Same |
| **Keypad event (new)** | one per keypad slot | enabled, **decision mask**, up to 4 action IDs | **MQTT/HTTP only**, for the decisions in the mask |

- **Rule capacity.** Capacity becomes credentials + 2 × keypads: 136 on ESP32, 72 on C3. Credential, action and keypad capacities are unchanged.
- **Priority.** The generic core keeps several rules per selector for its own callers and tests, now ordered by rule ID. The `priority` field is always zero in every native profile and is removed from memory. The wire field is written as 0 and ignored on read; profiles with a nonzero value are rejected as today by native validation.
- **Compact in-memory rule record:** `id u32, credential_id u32, keypad u64, generation u32, kind/enabled u8, schedule u8, decision_mask u8, action_count u8, action_ids[4] u32`. That is 40 B, against 56 B today. The record keeps the keypad ID rather than a slot index, so the existing slot-remapping rules need no new invariant.

**Decision mask and reasons.** A keypad event rule fires only for **verified events attributed to a bound keypad**:

| Decision | Trigger bit | `${decision}` | `${reason}` |
| --- | --- | --- | --- |
| Allowed | allowed | `allowed` | empty |
| Unknown credential | unknown | `denied` | `unknown_credential` |
| Disabled credential | disabled | `denied` | `disabled_credential` |
| No rule / no action | no_rule | `denied` | `no_rule` |
| Outside schedule (new) | schedule | `denied` | `outside_schedule` |
| No valid clock (new, if fail-closed) | schedule | `denied` | `no_clock` |

The following never trigger any action, notifications included: unverified events, invalid frames, events from an unbound device, stale events, and events with a wrong generation. They are not attributable, and acting on them would let a radio attacker trigger traffic.

**Per-event action limit.**
- An event can match its credential or Lock rule (up to 4, allow only) and its keypad's event rule (up to 4). The functional maximum is therefore **8**, which is the native plan capacity.
- No arbitrary lower bound is introduced.
- The history record (SKAH, unchanged) keeps the first four ID/outcome pairs, the total count and the text summary. This is the existing behavior beyond four. The UI shows "+N more" from the count.
- Credential actions are placed first, so GPIO outcomes are always among the recorded pairs.

**Executor invariant (structural safety).**
- `skac_executor_submit` keeps rejecting every plan whose decision is not `ALLOW` if it contains any non-network action. The check happens during prevalidation, before any effect.
- Network-only non-allow plans are accepted.
- Settings validation also refuses saving a GPIO action in a keypad event rule. This is defense in depth; the executor is the single choke point.

## 3. Access schedules and time

- **Schedule table:** 8 schedules, each with a name of up to 47 bytes and up to 4 weekly windows `{days mask, start minute, end minute}`.
  - A window with `end <= start` crosses midnight and belongs to its start day.
  - Schedule ID 0 means "always". Deleting a schedule that is referenced is refused, as with actions.
  - Capacity and shape are pending as **D4**.
- **Evaluation:** in the pure evaluator, from the ingress wall time and its validity flag, which are captured before queueing as today.
  - The local time is computed with `localtime_r` using the configured POSIX TZ.
  - `tzset()` runs only when the setting is applied.
  - B3 verifies on both targets, with the heap counters around an event, that `localtime_r` does not allocate. If it does, a fixed-rule converter for the POSIX TZ string replaces it inside the same increment.
- **Timezone:** a POSIX TZ string of up to 63 bytes, stored with the NTP settings in device settings under a new NVS key. Older firmware ignores it.
  - The UI offers presets with a free-text field.
  - Default: UTC.
- **No valid clock:** the behavior for scheduled credentials is pending as **D2**. Unscheduled credentials never depend on the clock.
- **Security note:** LAN NTP is unauthenticated. A schedule is an access-policy convenience against ordinary use, not a boundary against a network attacker who can spoof time. The UI help and the security documentation state this.

## 4. Conditional actions and variables

- **Captured, not recomputed.** `${decision}` and `${reason}` are captured when the plan is dispatched, as one byte each in `dispatch_context_t`, `publication_t` and the HTTP queue entry. They are never re-evaluated in a worker after a clock or configuration change. Values are the stable tokens in the table above.
- **Same engine as the existing variables.** They are expanded by the existing ADR-038 substitution engine, with the same escaping modes. In Manual Test they are `allowed`/empty.
- **Bounded flooding.** Deny notifications are bounded by the existing eight-entry MQTT/HTTP queues; drops are counted. No rate limiter is added.

## 5. Engine contract and memory

**Caller-sized buffers (from the Astra review).**
- The plan header stays as it is. The entries and outcomes become caller-owned arrays passed with their capacity:

  | Caller | Capacity | Plan | Report |
  | --- | --- | --- | --- |
  | Generic core API (wrapper, tests) | 128 | as today | as today |
  | Native event path | 8 | about 208 B | about 70 B |
  | Manual Test | 1 | a few tens of bytes on the `httpd` stack | — |

- Manual Test therefore needs **no heap** (−2,608 B contiguous allocation per test).
- A writer that would exceed the capacity zeroes the output and rejects the whole plan before any effect.
- Host tests cover the three capacities.

**Other changes:**
- **Plan path.** Disabled-output filtering moves from `access_manager` into executor prevalidation, so Manual Test and events share one path.
- **Observation cache.** The cache stores `access_observed_t` (40 B) instead of `input_t` plus decision (64 B): 32 entries, −768 B on each chip.
- **Stacks.** The `local-access` stack (6,144 B) is resized only after B6 measures the new code with keypad events and full plans on that target, keeping at least 1 KiB unused also on error, rebind, full-queue and pulse-expiry paths. Network worker stacks stay unchanged. Without real keypad events on the C3, its stack stays at 6,144 B.

**RAM budget (binding).**
- **Net static delta ≤ 0 B on both targets** against the stabilization closure (`af36917`), checked by an ELF/map comparison in every increment.
- **No new heap in the local path, no new task.**

Calculated contributions:

| Item | ESP32 | C3 |
| --- | ---: | ---: |
| Rule compaction (132→136 × 56→40 B) | −1,952 B | −928 B (68→72) |
| Observation cache | −768 B | −768 B |
| Schedule table (8 × ~76 B) | +608 B | +608 B |
| Timezone string | +64 B | +64 B |
| Decision/reason bytes in queue entries | < +100 B | < +100 B |
| **Expected net static** | **≈ −1.9 KB** | **≈ −0.9 KB** |
| Manual Test heap per test | −2,608 B | −2,608 B |
| `local-access` frame per event | ≈ −2.9 KB (stack size unchanged until measured) | same |

Edit candidates shrink by the same static delta. The stabilization residuals (section 8) must not get worse; Phase B re-runs both acceptance profiles at the end.

## 6. Network action time validity (finding from both reviews)

- **Defect (current firmware).**
  - The HTTP worker checks freshness (2 s from the event), revision, Wi-Fi session and health *before* `access_http_send()`, which then waits up to 30 s for the TLS gate.
  - A request can therefore start up to about 30 s after the event, with configuration changes during the wait not rechecked.
  - Because the worker is sequential, a second HTTPS action of the same event is admitted only after the first finishes (TLS takes 1–3 s). It then usually fails the 2 s check and is dropped.
  - This affects today's multi-HTTPS credentials. Phase B makes it common, since a credential action and a keypad notification are two requests.
- **Fix (B1).**
  - The worker acquires the TLS gate itself, with its wait bounded by the remaining deadline.
  - It then performs the final revision, deadline, Wi-Fi and health recheck while holding the gate, and transmits with the gate held.
  - An expired request is counted as dropped and never sent.
  - A configuration edit is already refused while the gate is held, so the rechecked revision stays valid through transmission.
  - MQTT keeps its 2 s rule: it never waits on the gate.
- **The deadline value** (how late an HTTP action may still start) is a functional decision: **D3**.

## 7. Persistence, compatibility, migration and rollback

- **SKAP v6.**
  - Adds the schedule table, the per-rule `schedule` and `decision_mask` bytes, and the keypad-event rule kind.
  - Readers accept v1–v6.
  - The writer keeps choosing the **lowest version that represents the profile**, as today. Profiles without schedules or keypad event rules are still written as v5, v4 or v2, byte-identical to the current firmware. Golden-byte tests enforce this.
- **No forced migration.** An existing profile loads unchanged. The first save after upgrade rewrites it in the same version, unless a Phase B feature is added.
- **SKAH stays unchanged.**
  - New decision codes are new values of the existing byte.
  - Older firmware shows them as unknown outcomes.
  - The record layout, retention and NVS budget are untouched.
- **Backups.** The compact backup uses the same codec. A v6 backup is rejected cleanly by older firmware through its version check.
- **Application rollback** to a pre-Phase B image:
  - **v5 or lower profile:** loads normally.
  - **v6 profile:** the older image fails decoding at boot. It reports `storage_error`, keeps all outputs inactive, runs with an empty policy and does not touch the stored banks. Re-installing the Phase B image restores everything.
  - **Warning:** an edit saved on the older image replaces the stored profile. The documented downgrade procedure is to remove schedules and keypad event rules first, so the profile drops to v5, or to export a backup.
  - B2 adds a host test that runs the current release decoder against a v6 profile and checks the clean rejection without writes.
- **Timezone NVS key.** New key; older firmware ignores it. No existing NVS key, partition or wire format changes.

## 8. Stabilization residuals carried into Phase B

Phase B must not worsen these, and re-measures them in B6:

- **R1.** C3 with MQTT enabled at the realistic rate: minimum heap 3,200 B, idle largest block 16 KiB and 7 small Wi-Fi allocation failures, with all functions intact.
- **R2.** Extreme-stress minima on both targets.
- **R3.** MQTT over TLS cannot be verified on the bench, because the broker uses a private CA.
- **R5.** The C3 has no real keypad events.

The full register is in the [resource plan](RESOURCE_PLAN.md#closure-and-residual-issues).

## 9. Functional decisions for the maintainer (pending)

| ID | Decision | Recommendation |
| --- | --- | --- |
| D1 | Meaning of "conditional actions" | Keypad event notifications as in section 2: network-only, per keypad, selected by decision outcome, including allowed events. No time conditions on individual action assignments. |
| D2 | Scheduled credential when no valid clock | Fail closed: deny with `no_clock`. Unscheduled credentials unaffected. |
| D3 | Latest start of an HTTP action after its event | 10 s, equal to the maximum action timeout. Later requests are dropped, never sent late. |
| D4 | Schedule shape and capacity | 8 schedules × 4 weekly windows, overnight allowed, no dates or holidays. Applies to credentials and Lock. |

## 10. Increments

Each increment is small, host-tested, built for both targets, installed on both bench boards by application-only OTA and committed with evidence. Physical tests are concentrated in B6.

| Increment | Content | Depends on | Verification |
| --- | --- | --- | --- |
| **B1** Engine contract and network deadline | Caller-sized plan/report buffers (128/8/1), Manual Test without heap, plan-path unification, executor non-allow network-only invariant, observation cache, HTTP gate-then-recheck with deadline | D3 for the deadline value only (default 2 s kept until answered) | Host: plan/executor equivalence at 128/8/1, overflow rejection, last-entry invalid, repeated and ordered actions, pulse on same output, fault, stale revision, deadline expiry and edit during gate wait. ELF delta. Bench: synthetic Manual Test scenario |
| **B2** Rule record and SKAP v6 | Compact rule record, rule kinds and fields (unused), v6 codec, minimum-version writer, rollback test | — | Golden bytes v1–v5 unchanged, v6 round-trip, old-decoder rejection, lifecycle/restore/generation tests. Bench: `verify` of both real profiles across OTA |
| **B3** Time and schedules | TZ setting, schedule table and edit ops, evaluator check, new reasons, UI | D2, D4 | Host decision matrix (window edges, overnight, DST both directions, no clock, deleted/referenced schedule). Device: no allocation in `localtime_r` |
| **B4** Keypad event rules | Rules, edit ops, evaluator emission by mask, keypad-page UI, history labels | D1 | Host: mask × decision matrix, unattributable events never act, GPIO rejected in non-allow plans |
| **B5** Variables | `${decision}`, `${reason}` captured at dispatch, editor help | B4 | Host expansion and escaping tests |
| **B6** Acceptance | One physical campaign on both targets: keypad presses (allow, unknown, outside schedule), notification delivery, both resource profiles, stack measurement and any resize, then a short re-check | B1–B5 | Updated acceptance record |

B1 and B2 do not depend on the pending decisions, except the deadline value, and can start immediately.
