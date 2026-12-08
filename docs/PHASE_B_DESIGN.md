# Phase B design — Access Schedules & Conditional Actions

**Status:** Official direction, accepted by the maintainer on 2026-12-05 ([ADR-041](DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract)). Persistence follows [ADR-042](DECISIONS.md#adr-042--no-backward-compatibility-before-the-first-public-release) (2026-12-06). All functional decisions are resolved (section 9). **Implemented** on 2026-12-06 as one candidate (B3–B5 together, plus single-use credentials); where the implementation differs from the earlier plan, section 11 is authoritative.

**Inputs:**
- [ROADMAP](ROADMAP.md) stage 5.
- [ADR-040](DECISIONS.md#adr-040--deterministic-resource-model-and-stabilization-before-phase-b) with its 2026-12-05 closure.
- [ADR-038](DECISIONS.md#adr-038--optional-http-request-actions).
- The two independent action-engine reports: [ACTION_ENGINE_EVOLUTION.md](history/ACTION_ENGINE_EVOLUTION.md) and the maintainer-supplied review by Astra. Their conclusions are merged here.

**Fixed:**
- Deterministic static memory and declared capacities.
- KISS.
- No heap and no waiting in the local path.
- Unknown, unverified, invalid or ambiguous events never run any action.

## 1. Scope

Phase B scope as defined by the maintainer: access schedules, timezone-based authorization, decision/reason substitutions and denied-access actions.

1. **Access schedules.** A credential can be restricted to weekly time windows in a configured timezone. (Implemented on credentials only: the Lock button has no schedule, section 11.)
2. **Conditional actions (denied-access actions).** Each action already assigned to a credential gets a condition: **always**, **OK only** or **KO only**. (Lock actions stay OK only, section 11.)
6. **Single-use credentials** (maintainer request, 2026-12-06): section 11.
3. **Notification variables** `${decision}` and `${reason}`.
4. **Engine contract** (maintainer decisions from the two reviews):
   - fixed plan and report buffers sized by each caller's contract;
   - no heap in Manual Test;
   - compact rule records that carry the new fields;
   - compact observation cache;
   - stack resizing only from measurement.
5. **Network action time validity.** The deadline is checked after the TLS gate is acquired (section 6).

Out of scope:
- **Negative LED/beep feedback on the keypad.** The earlier experiment was never completed, so feasibility is unknown. It needs a separate experiment with physical observation before any design.
- Holidays, dates and calendars.
- Generic expressions and scripting.
- Cloud credential metadata.
- MQTT TLS custom CA (residual R3).
- Any Wi-Fi, BLE or IRAM tuning.

## 2. Rule model and conditions

The rule tables and their capacities are unchanged: one rule per credential (`rule.id == credential_id`) and one Lock rule per keypad slot, each with up to 4 action IDs. Phase B adds:

- **`schedule`** on the credential (implemented there, not on the rule): 0 means always valid; 1–4 references a schedule.
- **`conditions`** on each rule: 2 bits per assigned action, packed into one byte. The values are `OK` (default, today's behavior), `KO` and `ALWAYS`. Lock rules accept only `OK`.

**Decisions** for a verified event from a bound keypad:

| Situation | Decision | `${decision}` | `${reason}` | Actions run |
| --- | --- | --- | --- | --- |
| Known, enabled, within schedule (or unscheduled) | allowed | `allowed` | empty | `OK` and `ALWAYS` |
| Known, disabled | denied | `denied` | `disabled` | `KO` and `ALWAYS` |
| Known, outside its schedule | denied | `denied` | `outside_schedule` | `KO` and `ALWAYS` |
| Known, scheduled, no valid clock (fail-closed, D2) | denied | `denied` | `no_clock` | `KO` and `ALWAYS` |
| Unknown credential, no Lock rule | denied | — | — | none (history only, as today) |
| Unverified, invalid, unbound, stale, wrong generation | denied | — | — | none (history only) |

- **Disabled credentials.** Today a disabled credential runs nothing. With the defaults (all existing assignments are `OK`) it still runs nothing. It runs actions only if the administrator assigns `KO` or `ALWAYS`.
- **Lock events** are always `allowed` through the Lock rule: the button identifies no person, so it has no schedule, no single use and no KO/ALWAYS actions.

**Per-event limit: 4.**
- The limit follows from the functional model: exactly one rule can match an event, with at most 4 assignments, each run or skipped by its condition.
- It equals the UI limit and the history record (SKAH keeps four ID/outcome pairs). Every executed action is therefore fully recorded.

**Conditions apply to every action kind (D5).**
- `KO` and `ALWAYS` are allowed for GPIO, MQTT and HTTP alike, for example a buzzer or a notification on a denied access.
- There is no kind-specific restriction. A webhook or an MQTT command can open a door as well as a relay, so singling out GPIO would add no safety.
- The editor shows one general warning whenever a condition other than `OK` is selected: the action also runs when access is denied, so an opening action set to `ALWAYS` defeats disabling and schedules. The administrator is responsible for the choice.
- AGENTS.md is updated: denials of known, verified credentials may run actions explicitly conditioned on KO or ALWAYS, while unknown, unverified, invalid or ambiguous events never run actions.

**Executor invariant.**
- `skac_executor_submit` accepts a plan only if its decision is `ALLOW`, or a known-credential denial (`DISABLED`, `OUTSIDE_SCHEDULE`, `NO_CLOCK`) that the evaluator produced from a rule. Every other decision is rejected during prevalidation, before any effect.
- The evaluator is the only producer of plans, and selects actions by condition.

**Compact in-memory rule record (consolidated for B2a, 2026-12-05, after the independent review):**

```c
uint64_t keypad, pairing_generation;   // Lock selector, full width
uint32_t id, credential_id;
uint32_t action_ids[SKAC_RULE_ACTIONS];
uint16_t priority;                     // kept: ordering is unchanged
uint8_t event_kind, action_count;      // event_kind holds skac_event_kind_t
bool enabled;                          // 45 B used, 48 B with alignment
```

- 48 B against 56 B today: −1,056 B (ESP32, 132 rules) and −544 B (C3, 68 rules), in static RAM and in every dense edit or restore candidate.
- The three padding bytes can hold `schedule` and `conditions` in a later increment without growing the record.
- **Why not 40 B.** The earlier 40 B layout dropped `priority` and stored the generation in 32 bits. The review showed both conflict with the compatibility promise:
  - the decoder reads `priority`, the native validator accepts any value, the writer preserves it and the generic core orders by it before the rule ID (`test_access.c` relies on priorities 10/20);
  - the wire generation is already 32-bit (writer and native validator reject larger values), but the generic core binds 64-bit generations.
  With both kept, 40 B needs a credential/Lock union *and* bit-packed kind, enabled and count. That makes invalid wire combinations unrepresentable instead of rejected and touches every rule access. The maintainer accepted 40 B only if it costs neither simplicity nor correctness, so B2a uses the natural 48 B layout.
- **No functional change.** Evaluation, ordering, validation, executor, revisions and workers are unchanged. The SKAP encoder emits the same bytes (v2/v4/v5), guarded by `tests/host/test_rule_golden.c` with digests recorded from the B1 encoder. No SKAP v6 in B2a.
- **Save-path side effect.** `sizeof(access_settings_t)` drives the dense-candidate choice (largest free block ≥ size, and stored size ≥ size/2). A smaller type makes the dense path available slightly more often; both paths must be measured under fragmentation.
- The keypad ID stays in the record, so no new slot-remapping invariant is needed.

## 3. Access schedules and time

- **Schedule table (D4): 4 schedules**, each with a name (up to 23 bytes) and up to 4 weekly windows `{days mask, start minute, end minute}`. Days bit 0 is Monday; `end` is exclusive.
  - A window with `end < start` crosses midnight and belongs to its start day; `start == end` is refused.
  - Deleting a referenced schedule is refused, as with actions.
  - No dates or holidays.
- **Evaluation:** in the pure evaluator, from the ingress wall time and its validity flag, which are captured before queueing as today.
  - Local time comes from `localtime_r` with the configured POSIX TZ.
  - `setenv("TZ")` and `tzset()` run only when the setting is applied (boot and save), inside `access_manager_set_timezone()` under the access mutex that also serializes policy evaluation.
  - ESP-IDF v6 links picolibc, whose `localtime_r` re-parses `TZ` on every call (`getenv`, `sscanf`, `strtoul`, `__tzcalc_limits`) and never allocates: `_tzset_unlocked` calls no allocator in the linked image. This runs only for scheduled credentials. Its stack use in `local-access` is measured with a physical scheduled event (section 11).
- **Timezone:** a POSIX TZ string of up to 63 bytes (`[A-Za-z0-9+-,./:<>]`), stored with the NTP server (NVS key `wifi/timezone`).
  - The UI offers a free-text field with examples. DST is automatic through the TZ rule.
  - Default: `UTC0`.
- **No valid clock (D2): fail-closed.** A scheduled credential is denied with `no_clock`. Unscheduled credentials never depend on the clock.
- **Security note:** LAN NTP is unauthenticated. A schedule is an access-policy convenience against ordinary use, not a boundary against an attacker who can spoof network time. The UI help and the security documentation say so.

## 4. Variables

- `${decision}` (`allowed` or `denied`) and `${reason}` (empty, `disabled`, `outside_schedule` or `no_clock`) are captured when the plan is dispatched. They are stored as one byte each in `dispatch_context_t`, `publication_t` and the HTTP queue entry.
- They are never re-evaluated in a worker after a clock or configuration change.
- They are expanded by the existing ADR-038 engine with the same escaping modes.
- In Manual Test they are `allowed` and empty.

## 5. Engine contract and memory

**Caller-sized buffers (from the Astra review).**
- The plan header stays as it is. Entries and outcomes become caller-owned arrays passed with their capacity:

  | Caller | Capacity | Plan | Report |
  | --- | --- | --- | --- |
  | Generic core API (wrapper, tests) | 128 | as today | as today |
  | Native event path | 4 | about 128 B | about 40 B |
  | Manual Test | 1 | a few tens of bytes on the `httpd` stack | — |

- Manual Test needs **no heap** (−2,608 B contiguous per test).
- A writer that would exceed its capacity zeroes the output and rejects the whole plan before any effect.

**Other changes:**
- **Plan path.** Disabled-output filtering moves from `access_manager` into executor prevalidation, so Manual Test and events share one path.
- **Observation cache.** The cache stores `access_observed_t` (40 B) instead of `input_t` plus decision (64 B): 32 entries, −768 B on each chip.
- **Stacks.** The `local-access` stack (6,144 B) is resized only after B6 measures the new code with keypad events on that target. At least 1 KiB must stay unused, also on error, rebind, full-queue and pulse-expiry paths. Network worker stacks are unchanged. Without real keypad events on the C3 (residual R5), the C3 stack stays at 6,144 B.

**RAM budget (binding).**
- **Net static delta ≤ 0 B on both targets** against the stabilization closure (`af36917`), checked by an ELF/map comparison in every increment.
- **No new heap in the local path, no new task.**

Calculated contributions:

| Item | ESP32 | C3 |
| --- | ---: | ---: |
| Rule compaction (132/68 rules, 56→48 B, B2a) | −1,056 B | −544 B |
| Observation cache | −768 B | −768 B |
| Schedule table (4 × ~76 B) | +304 B | +304 B |
| Timezone string | +64 B | +64 B |
| Decision/reason bytes in queue entries | < +100 B | < +100 B |
| **Expected net static** | **≈ −1.4 KB** | **≈ −0.9 KB** |
| Manual Test heap per test | −2,608 B | −2,608 B |
| `local-access` frame per event | ≈ −3.0 KB (stack size unchanged until measured) | same |

Edit candidates shrink by the same static delta. The stabilization residuals must not worsen; Phase B re-runs both acceptance profiles at the end.

## 6. Network action time validity

- **Defect (current firmware).**
  - The HTTP worker checks freshness (2 s from the event), revision, Wi-Fi session and health *before* `access_http_send()`, which then waits up to 30 s for the TLS gate.
  - A request can therefore start about 30 s late, and configuration changes during the wait are not rechecked.
  - Because the worker is sequential, a second HTTPS action of the same event is admitted only after the first completes (TLS takes 1–3 s). It then usually fails the 2 s check and is dropped.
- **Fix (B1).**
  - The worker acquires the TLS gate itself, with its wait bounded by the remaining deadline.
  - It then performs the final revision, deadline, Wi-Fi and health recheck while holding the gate, and transmits with the gate held.
  - Configuration edits are refused while the gate is held, so the rechecked revision stays valid through transmission.
  - An expired request is counted as dropped and never sent.
  - Plain HTTP uses the same deadline without the gate.
- **Deadline (D3): 10 s from the event**, equal to the maximum action timeout.
  - The maintainer had no preference, so the technical lead chose it.
  - Several HTTPS actions of one event can all start, and no request starts more than 10 s after the event.
  - MQTT keeps its 2 s rule: it never waits on the gate.

## 7. Persistence (ADR-042: no compatibility before the first public release)

> **Implemented differently (2026-12-06), see section 11:** one SKAP v6 carries all Phase B fields; the v1–v5 decode branches are kept read-only so the bench boards upgraded without a profile replacement; the JSON backup is schema 5. The text below is the earlier plan.

- **One format at a time.** The firmware writes only the current SKAP version and reads only that version. Any other version, a trailing byte or a bad CRC gives `storage_error`, an empty policy and inactive outputs, and the stored banks stay untouched. This is today's fail-closed path; no migration, no minimum-version writer, no downgrade support.
- **Fields land with their feature.**
  - B3 introduces SKAP v6: the schedule table, then one `schedule` byte per rule.
  - B4 introduces SKAP v7: one `conditions` byte per rule (2 bits per action slot: OK, KO, ALWAYS).
  - A firmware never stores a field its evaluator does not enforce, so the version check is the whole capability gate.
- **JSON backup.** It stays at schema 4. The reader refuses unknown members, so a restriction is never dropped silently. New members are optional, and their absence means today's behavior: no schedule, OK only.
- **Codec cleanup in B3.** The codec is rewritten there anyway. The v1–v4 decode branches, the minimum-version writer, the legacy-wiring decode and the UI's older compact labels are removed with it, and the flash saving is measured. Other legacy readers (JSON `state` storage, JSON schema < 4, Touch `pair` record) are removed only after a read-only bench check shows that no board depends on them. Each removal needs maintainer authorization.
- **Bench transition at each format change:**
  1. Export a JSON backup from each board.
  2. Install the new image by application-only OTA. The boot reports `storage_error` with outputs inactive. This is expected and nothing is erased.
  3. Restore the backup, which overwrites the old profile. This restore needs the maintainer's explicit authorization for each board.
  4. Re-enter any secrets the export omits.
  5. Verify the board.
  Wi-Fi, MQTT settings and keypad pairing live in separate NVS keys and are not affected.
- **Downgrade across a format change is unsupported.** An older image shows `storage_error`. An edit saved on it would replace the newer profile, so restore a matching backup instead.
- **SKAH, the partition layout and the other NVS keys are unchanged.** The timezone gets a new key in B3.
- **Tests.**
  - One golden digest per current format, replaced on purpose when the format changes.
  - Round-trip at full capacity.
  - Rejection of other versions, trailing bytes and bad CRC.
  - No cross-version tests.

## 8. Stabilization residuals carried into Phase B

Phase B must not worsen these, and re-measures them in B6:

- **R1.** C3 with MQTT enabled at the realistic rate.
- **R2.** Extreme-stress minima on both targets.
- **R5.** No real keypad events on the C3.

R4 (HTTP freshness) is fixed in B1. The full register is in the [resource plan](RESOURCE_PLAN.md#closure-and-residual-issues).

## 9. Functional decisions (resolved on 2026-12-05)

| ID | Decision | Resolution |
| --- | --- | --- |
| D1 | Meaning of conditional / denied-access actions | Per-assignment condition on existing credential and Lock actions: always, OK only, KO only. Maintainer model |
| D2 | Scheduled credential without a valid clock | Fail-closed: deny with `no_clock` |
| D3 | Latest start of an HTTP action | 10 s from the event. The maintainer had no preference; technical-lead choice |
| D4 | Schedule capacity | 4 schedules × 4 weekly windows, overnight allowed, no dates |
| D5 | Action kinds allowed on KO/ALWAYS | All kinds alike (a webhook can open a door too), with one general UI warning for any non-OK condition; AGENTS.md updated |

## 10. Increments

Each increment is small, host-tested, built for both targets, installed on both bench boards by application-only OTA and committed with evidence. Physical tests are concentrated in B6.

| Increment | Content | Verification |
| --- | --- | --- |
| **B1** Engine contract and network deadline | Caller-sized plan/report buffers (128/4/1), Manual Test without heap, plan-path unification, observation cache, HTTP gate-then-recheck with the 10 s deadline | Host: plan/executor equivalence at 128/4/1, overflow rejection, last entry invalid, repeated and ordered actions, pulse on the same output, fault, stale revision, deadline expiry, edit during gate wait. ELF delta. Bench: synthetic Manual Test scenario |
| **B2a** Rule record (accepted 2026-12-05, tag `phase-b-b2a`) | 48 B rule record, no new fields, no functional change, no SKAP v6 | Golden SKAP bytes equal to B1, round-trip, full host suite. ELF/map delta both targets. Bench: profile `verify` across OTA, dense and fragmented save paths |
| ~~B2b~~ | Dropped by ADR-042: its fields land with B3 and B4. The superseded preparation is kept in [PHASE_B_B2B_PREPARATION.md](history/PHASE_B_B2B_PREPARATION.md) | — |
| **B3** Time and schedules | SKAP v6 (schedule table, rule `schedule` byte) with the codec cleanup of section 7, TZ setting, schedule table and edit ops, evaluator check, `outside_schedule`/`no_clock`, UI | Host decision matrix: window edges, overnight, DST both directions, no clock, referenced schedule deletion. Device: no allocation in `localtime_r` |
| **B4** Conditions | SKAP v7 (rule `conditions` byte), per-assignment condition, evaluator selection, executor decision invariant, UI selector and non-OK warning, history labels | Host: condition × decision matrix; unknown/unverified events never act; existing profiles behave identically |
| **B5** Variables | `${decision}`, `${reason}` captured at dispatch, editor help | Host expansion and escaping tests |
| **B6** Acceptance | One physical campaign on both targets: keypad presses for OK, disabled and outside schedule; condition outcomes; both resource profiles; stack measurement and any resize, then a short re-check | Updated acceptance record |

B3, B4 and B5 were implemented together with single use as one candidate (commits `6247665`, `9a61789`, `34949e9`, `2b92def`); B6 is the acceptance below.

## 11. Implementation record (2026-12-06)

**Model as implemented.**
- Credentials carry `schedule` (0–4) and `single_use`; rules carry `conditions`. The Lock button had none of them; superseded by [section 12](#12-closure-lock-credential-clock-card-and-one-format-2026-12-06).
- Evaluation: unknown credential → denied, no actions. Disabled → `disabled`. Scheduled → `no_clock` without a valid wall time, else `outside_schedule` when no window matches. Allowed with no remaining action → `no_rule` (superseded by [section 13](#13-closure-corrections-2026-12-06): `no_rule` now means no enabled rule).
- Plan: `ALLOW` selects `OK`/`ALWAYS`, a known denial selects `KO`/`ALWAYS`. Disabled actions and actions on disabled outputs are skipped as before. The executor admits only `ALLOW` or a known denial.
- Decision codes 8 (`outside_schedule`) and 9 (`no_clock`) are recorded in history and shown as denial reasons.

**Single-use credentials.**
- An option on the credential: after the first *authorized* access the credential is disabled. It keeps its name, actions, schedule and conditions and can be re-enabled manually. No counter.
- Write-ahead, fail-closed: in the local-access task, once the final decision is `allowed` (after schedule and output filtering, before any effect), the manager takes the edit lock with zero wait, writes the marker `u<credential id>` in NVS namespace `skac_used` (partition `config`) and commits it, then disables the credential in RAM. If the lock is busy (a save in progress) or NVS fails, the access is denied as stale and nothing runs.
- A second presentation is evaluated against the disabled credential: `disabled`, so only its KO/ALWAYS actions can run.
- Boot re-applies the markers to the loaded profile; every successful profile save stores the disabled state and erases the markers. Saves and consumption both hold the edit lock, so a save cannot drop a fresh marker. (Marker supersession by generation replaces the erase as the correctness mechanism: [section 13](#13-closure-corrections-2026-12-06).)
- The policy revision is not changed, so in-flight MQTT/HTTP actions of other accesses stay valid. A `consumed` counter in the access status is required by every credential edit: an editor opened before a consumption is refused ("Configuration changed. Refresh and try again.") and cannot silently re-enable the credential. The UI reloads the configuration when the counter changes.

**Persistence.**
- SKAP v6 is the only format written. It adds per credential `schedule` (u8) and `single_use` (bool), per rule `conditions` (u8), and four schedule slots. The decoder still read v1–v5 (all Phase B fields at their defaults), a deliberate exception to ADR-042 §3, closed in section 12: the bench boards then upgrade by OTA without a restore, whose JSON backup omits HTTP action secrets. No legacy component outside Phase B was cleaned up.
- Maximum profile: 22,965 B with empty schedules, 23,145 B with four full schedules (budget 24,576 B). The candidate admission reserve is 23,141 B (ESP32) and 15,589 B (C3).
- JSON backup schema 5 adds `schedules` and the credential `schedule`/`single_use`, and `conditions` beside `actions`. A schema 5 file needs every root member, and a schema < 5 file with `schedules` is refused. Firmware before Phase B refuses schema 5 and SKAP v6, so a backup with restrictions is never applied without them. The settings export accepts compact profile v6.

**Measured static cost against B2a (`build/b1/phase-b`).**

| | ESP32 | C3 |
| --- | ---: | ---: |
| DRAM (static) | +328 B (84,559 → 84,887) | +344 B (153,993 → 154,337) |
| of which schedule table + single-use state | +208 B | +208 B |
| of which libc time zone state (`tzinfo`, names) | ≈ +120 B | ≈ +130 B |
| Flash code + data | +10,140 B | +10,490 B |
| Application image / OTA slot (1,900,544 B) | 1,378,336 B (72.5 %) | 1,465,328 B (77.1 %) |

The static cost is covered by the measured B1/B2a savings against `af36917` (−1,824 B ESP32, −1,312 B C3): cumulative −1,496 B and −968 B. Bench evidence: [evidence/phase-b](evidence/phase-b/README.md). The section 5 estimate assumed 76 B schedules and a separate TZ buffer; the measured values replace it.

## 12. Closure: Lock credential, clock card and one format (2026-12-06)

Maintainer requests before the final Phase B acceptance.

**Clock and time zone.**
- The administrator picks a geographic zone (IANA name). The browser derives its POSIX rule, DST included, from the platform time zone data: daily offset scan plus binary search for transitions. No time zone database is in the firmware.
- On a board without a zone, UTC is shown selected because that is what the board uses. The list starts with UTC, then the browser's own zone marked "this browser", then every zone. Each entry shows its current UTC offset, for example "Europe/Rome (UTC+1)". "Custom rule" is last.
- The POSIX rule stays available under "Advanced" as a custom rule.
- The board stores the rule (`wifi/timezone`) and the zone name (`wifi/tz_name`, at most 47 characters).
- The clock card shows:
  - the board's effective local time;
  - when NTP last synchronized, or that it never has;
  - one "Save clock settings" action for server and zone.
- Derived rules were checked against the host's zoneinfo for 11 zones in the browser test.

**Lock button as a credential (ADR-041 Lock amendment).**
- The Lock button is the keypad's credential with method `NONE` and reference 0. Evaluation, rules, conditions, schedules, single use, editor, history and persistence are the credential paths.
- One per keypad, created as "Lock button" (enabled, no actions) at association, profile reset and restore. It cannot be deleted.
- A Lock press on a keypad without a Lock credential is `no_rule`. A disabled or out-of-schedule Lock runs only KO/ALWAYS actions.
- Rule records: 48 → 32 B (no keypad, generation or event kind). Credential slots: personal capacity + one per keypad.

**One format (ADR-042 legacy removal).**
- Removed: SKAP v1–v6 decoding (SKAP v7 now), the JSON `state` profile and `storage_legacy`, history v1/v2, skac_config schema 1, the touch `pair`/`name` reader, device-settings schema 1, JSON profile schemas < 6, board template schemas < 4 and compact backup versions 1–6 in the UI.
- Older stored data fails closed (`storage_error`, inactive outputs). Older files are refused before any write, with an "older firmware" message.
- The admission reserve is now 21,537 B (ESP32) and 14,817 B (C3). Maximum SKAP v7: 21,361 B, within the 24,576 B budget.

**Measured static cost against the clock checkpoint (`build/b1/phase-b-tz` → `build/b1/phase-b-lock`).**

| | ESP32 | C3 |
| --- | ---: | ---: |
| DRAM (.data + .bss) | −1,952 B (84,895 → 82,943) | −928 B (64,345 → 63,417) |
| Flash code + data | −4,920 B | −5,570 B |
| Application image / OTA slot | 1,380,256 B (72.6 %) | 1,467,088 B (77.2 %) |

- The clock card cost +8 B DRAM on the ESP32 and 0 B on the C3.
- IRAM is unchanged.
- No stack size was changed.
- Bench state and verification: [evidence/phase-b](evidence/phase-b/README.md#closure-lock-credential-clock-card-and-one-format).

## 13. Closure corrections (2026-12-06)

Maintainer mandate after the Astra review: correct, document and measure; no new features.

**Keypad suspension (replaces `revoke_keypad`).**
- One persistent flag per keypad, set by `suspend_keypad` `{keypad, generation, suspended}` from the individual keypad page (Suspend keypad / Resume keypad). The page summary and the keypad list show a "Suspended" badge.
- While suspended, events are still identified and recorded in History, with decision 10 (`keypad suspended`). No action runs, KO/ALWAYS included, and no single-use credential is consumed. Unknown, unverified and stale events keep their own denial.
- Credentials, their enable flags, schedules, rules and the BLE association are unchanged. The flag survives reboots, backups and a new pairing generation (resuming is always explicit).
- Suspension does not solve reference reuse. After credentials are changed on the SwitchBot keypad, the administrator checks every mapping on the keypad page before resuming.
- The previous `revoke_keypad` command and its UI are removed.

**`no_rule`.**
- `no_rule` means the credential has no enabled rule: a credential without actions (the default Lock button included), or one whose rule a wiring change suspended.
- Conditions never change the authorization result. An enabled credential inside its schedule whose actions are all KO is `allowed`, with nothing to run. Disabled actions and actions on disabled outputs are filtered after the decision and never turn it into a denial.
- A single-use credential is consumed at its first authorized event, even if no action matches.

**Backups.** SKAP v8 and JSON profile schema 7 add the keypad `suspended` flag and each credential's `rule_enabled`. The JSON restore requires every restriction member (`enabled`, `schedule`, `single_use`, `actions`, `conditions`, `rule_enabled`, `suspended`), so a missing member is refused rather than read as "no restriction", and a rule suspended by a wiring change stays suspended.

**Single use.**
- The editor token (`consumed`) starts from the random boot ID, so an editor opened before a reboot is refused after it. Each view and backup window checks it together with the revision; the access envelope reports the token read with the configuration (the status block may already be newer).
- A marker stores the manifest generation of the profile it was written against. At boot, a marker at least as new as the loaded profile keeps the credential disabled; an older one was superseded by a later save, which already holds the credential's state, an explicit re-enable included. An unreadable marker or marker store counts as consumed. Erasing markers after a save is housekeeping only.
- No consumption while the access could not run: outputs paused for OTA, executor disarmed or faulted, or no durable profile (`storage_error`). The event is denied as `stale` (shown as "not run, try again") and the credential stays available.
- Accepted limit: while an MQTT publication holds the edit lock, a single-use access is denied the same way (not consumed); the user can retry. Ordinary credentials are not affected. MQTT is not restructured.

**Time zone.**
- The firmware validates the POSIX TZ grammar strictly: `std offset [dst [offset],date[/time],date[/time]]` (daylight time requires its transition rule: without one the C library would choose the dates; found at the B6 acceptance with `CET-1CEST`), names of three or more letters or `<…>`, offsets up to 24 h, dates `Mm.w.d`, `Jn` or `n`, rule times up to ±167 h. The clock request is validated before anything is saved, the NTP server included.
- A saved rule that cannot be read or applied leaves local time unknown: events carry no usable wall time, so scheduled credentials are denied as `no_clock`, and the clock card shows no local time. It never silently becomes UTC. A rule that was never saved is UTC.
- Limits (accepted): the browser derives one rule from the current year. Zones whose transition dates change between years (for example Morocco around Ramadan, or Israel's Friday-before-last-Sunday rule in some years) are approximated; the clock card warns when the next two years derive a different rule and asks to select the zone again each year, or to adjust the rule under Advanced. No time zone database and no per-country special case are added.

**Other fixes.**
- The boot check retries a failed image confirmation instead of giving up.
- Output pulse timing while MQTT holds the access mutex is not measured (no simple measurement without new instrumentation). The local worker ticks output deadlines every 10 ms when it gets the mutex; a long synchronous MQTT publish can lengthen a pulse. No new task, timer or IRAM change was made.

**Measured static cost against `39210b9` (`build/b1/phase-b-confirm`).**

| | ESP32 | C3 |
| --- | ---: | ---: |
| DRAM (.data + .bss) | 0 B (82,943) | 0 B (63,417) |
| IRAM | 0 B | 0 B |
| Flash code + data | +2,128 B | +2,184 B |
| Application image / OTA slot (1,900,544 B) | 1,382,448 B (72.7 %) | 1,469,392 B (77.3 %) |

- The keypad flag fits the existing padding of the device record. The view capture grows by 8 B of transient heap (2,240 → 2,248 B, host measurement).
- Admission reserve: 21,541 B (ESP32) and 14,821 B (C3), +4 B. Maximum SKAP v8: 21,365 B. The ESP32 HTTP headroom at maximum capacity is 3,035 B (was 3,039 B).

