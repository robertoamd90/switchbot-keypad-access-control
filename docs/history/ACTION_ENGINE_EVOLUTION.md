# Action engine: evolution assessment for Phase B

**Status:** input analysis, superseded as a decision record by [ADR-041](../DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract) and the [Phase B design](../PHASE_B_DESIGN.md), which merge it with the independent review. Notable differences adopted there: caller-sized plan buffers, per-assignment conditions (always/OK/KO) instead of keypad-level rules, a per-event limit of 4 derived from that model, rules keeping the keypad ID (40 B), and the network deadline fix. It proposes no firmware change by itself. It complements the independent action-engine review. Scope: the roadmap as written, which is Phase B (Access Schedules & Conditional Actions, with the `${decision}` and `${reason}` notification variables) and the ADR-040 gate. ADR-040, the deterministic memory model, the declared capacities and KISS are fixed inputs.

## 1. Current engine

| Layer | Code | Role | Memory |
| --- | --- | --- | --- |
| Normalized event | `skac_touch` → `access_manager` | Verified ingress with keypad, generation, method, reference and wall time | Queue entries |
| Policy | `skac_access_policy_t` inside `access_settings_t.core` | Credentials, actions, rules | ESP32 19,184 B, C3 9,968 B (static, plus each edit candidate) |
| Evaluator | `skac_access_evaluate` | Pure function: verification class, binding, freshness, credential lookup, rule match, plan. No I/O, no allocation | Plan 2,608 B on the `local-access` stack |
| Executor | `skac_executor_submit` | Prevalidates the whole plan; GPIO in plan order, then MQTT/HTTP enqueue; pulse timers in `tick` | 488 B static; report 536 B on the stack |
| Network workers | `mqtt-output`, `http-actions` | Revision, freshness and Wi-Fi generation rechecks; template expansion; one attempt | Fixed queues and stacks |

Sizes are measured on device (`/api/access/status`) and match a host `sizeof` build. Breakdown of the policy:

| Table | Entry | ESP32 | C3 |
| --- | ---: | ---: | ---: |
| Credentials (128/64) | 88 B | 11,264 B | 5,632 B |
| Rules (132/68) | 56 B | 7,392 B | 3,808 B |
| Actions (32) | 16 B | 512 B | 512 B |

The action details (`access_action_info_t`, 32 × 208 B = 6,656 B) sit beside the policy in `access_settings_t`.

### What the product actually uses

- The settings layer creates **exactly one rule per credential** (`rule_id == credential_id`) and one Lock rule per keypad, with at most `SKAC_RULE_ACTIONS` = 4 actions. `priority` is always zero.
- **Unused by the product:** the core's generality (several rules per selector, priority ordering, plans of up to `SKAC_PLAN_ACTIONS` = 128 actions). Host tests cover it.
- **The per-event maximum is 4 in three places:** the UI, the history record (`action_ids[4]`, `action_outcomes[4]`, SKAH) and the dispatch path. The plan and report are therefore sized 32 times larger than any event can use.
- **Other plan copies:**
  - Manual Test allocates its own 2,608 B plan from the heap on every test.
  - The local path filters disabled-output actions after evaluation in `access_manager`, outside the evaluator.
- `identity_id` (4 B per credential) is persisted but has no behavior.
- The executor accepts only `SKAC_DECISION_ALLOW` plans. This is the structural guarantee that denied, unknown or invalid events cannot drive outputs.

## 2. Is it an adequate base for Phase B?

**Yes.** The separation is the one Phase B needs:

- **Schedules and conditions are evaluation inputs.** They belong in the pure evaluator, where they are host-testable without hardware or network.
- **`${decision}` and `${reason}` are expansion inputs.** The unified substitution engine (ADR-038) already resolves event metadata in the workers. The two values travel in the existing publication and HTTP queue entries.
- **The executor's contract stays the same.** It prevalidates bounded plans and never performs I/O in the caller.

Nothing in Phase B requires a new engine, an expression language, dynamic tables or heap in the local path. A rewrite would discard the most validated part of the firmware, the local path that never failed in any S0–S2 run, without a functional gain.

## 3. Changes Phase B needs regardless

These follow from the roadmap text and existing constraints. They are not new features.

1. **Schedule data and reference.**
   - A fixed-capacity schedule table, with its capacity declared by the Phase B design, and a schedule reference on the rule.
   - New deny reasons, for example outside schedule, plus the reason for "no valid clock".
   - The no-clock behavior is already recorded as a Phase B product decision (RESOURCE_PLAN entry condition 3).
2. **Local time.** The firmware has no timezone setting today. Schedules in local time need one: a POSIX TZ string in device settings.
   - The evaluator must convert the ingress wall time without allocation. Newlib `localtime_r` after `tzset` at configuration time must be verified allocation-free on both targets before relying on it.
3. **Conditional actions.** `${decision}` and `${reason}` are only meaningful if some actions can run on events that are not allowed, for example a notification on a denied credential.
   - That needs a selector that is not a credential: per keypad and per decision class.
   - **Firm safety constraint (AGENTS.md):** unknown, invalid or ambiguous events cannot authorize physical actions. Non-allow plans must therefore be **network-only (MQTT/HTTP)**.
   - Enforce this in the executor's prevalidation, the single choke point, as well as in settings validation.
   - The exact scope of "conditional actions" must be fixed by the Phase B design. This assessment assumes only the decision-driven reading implied by the two variables.
4. **Variables.** Add `${decision}` and `${reason}` to the expansion engine, and a decision/reason byte to `dispatch_context_t`, `publication_t` and the HTTP queue entry.
5. **Persistence.** Schedules, rule conditions and the timezone must be saved, so Phase B requires a new SKAP version, with readers kept for v1–v5. SKAH needs no format change: the decision byte already exists, and new deny codes are new values. Decoders and the UI must label them.
6. **A defined per-event bound.** An event will be able to match a credential rule and a keypad-level conditional rule. The design must state the per-event maximum and keep it equal to what history records, 4 today. Otherwise history silently loses outcomes, which is a verifiability defect.

## 4. Simplification and compaction that fit this evolution

Each item is justified by Phase B touching the same structure anyway. Savings are calculated from the sizes above and must be confirmed by ELF and stack measurements.

| Change | Why with Phase B | RAM effect | Risk |
| --- | --- | --- | --- |
| **Plan and report bound = per-event maximum (4)** instead of 128; remove multi-rule priority ordering, or define it explicitly for the two rule classes | Phase B redefines rule matching (credential + conditional) and must state the bound (item 6). Aligns UI, plan, executor and SKAH. Removes untested product paths | Plan 2,608 → ~130 B, report 536 → ~40 B: ~3 KB less `local-access` stack needed (returned to heap only if the task stack is resized from measured high-water) and 2.5 KB less per Manual Test allocation | Low-moderate: local path, but simpler code and exhaustively testable |
| **Compact rule record carrying the Phase B fields.** Lock rules reference the device index plus a 32-bit generation instead of two 64-bit fields; priority removed; add schedule and condition bytes | Phase B must add fields to the rule anyway; one format change instead of two | ~56 → ~32–36 B per rule: about 2.6–3.2 KB on ESP32 and 1.4–1.6 KB on C3, in static RAM **and** in every edit candidate | Moderate: edit path, persistence mapping and generation scoping need the existing lifecycle tests plus new ones |
| **One plan path.** Manual Test uses a static plan of the new bound; disabled-output filtering moves into evaluation or executor validation | Removes a duplicate decision path that Phase B would otherwise have to extend | Removes the 2.6 KB heap allocation per test | Low |
| Drop the in-memory `identity_id` (keep the wire field) | Optional; no behavior | 512 B ESP32, 256 B C3 | Low, marginal: only if the credential struct is touched anyway |

Not recommended:

- **A generic rule or expression engine.** It conflicts with KISS, is harder to verify exhaustively, and the roadmap has no feature that needs it.
- **Folding rules into credentials.** It saves more RAM today, but Phase B's keypad-level conditional actions need a non-credential selector, so the table would return.
- **Action slot indices instead of stable IDs.** IDs are needed across edits and restores; the edit path would need remapping code for little gain.
- **Moving labels to flash.** This was already rejected (RESOURCE_PLAN): history and `${credential}` resolve labels at event time.

**Expected Phase B RAM.** Additions are small:
- the schedule table (for example 16 entries × 8 B = 128 B, if that capacity is chosen);
- two condition bytes per rule;
- a byte per queue entry;
- the timezone string.

With the rule and plan compaction above, Phase B is RAM-neutral or net-negative: about −2.5 KB static on ESP32 and −1.2 KB on C3 net of the additions, plus ~3 KB less stack need. That is well inside the 4 KB static budget suggested after the assisted acceptance.

## 5. Anticipate or integrate?

**Integrate into Phase B; do not anticipate.**

- **The dominant cost is re-validation of the local path, not the code:** host decision matrices, keypad presses on hardware, and the resource scenario. Phase B must change the evaluator, the rule record and SKAP and pay that cost anyway. Doing S3.1 now would pay it twice and reshape a structure Phase B immediately reshapes again.
- **Nothing is urgent.** Current margins are adequate for realistic use, and the local path has had zero allocation failures in every run.
- **Compaction serves Phase B.** It contributes ~4–6 KB per target (static plus stack) only if done with Phase B. Done alone as S3.1, the measured benefit is the 2.3–3 KB stack/plan part, with the full regression risk on the local path.

Order inside Phase B:
1. Bound and plan path (items in section 4, rows 1 and 3) with host tests.
2. Compact rule record plus SKAP v6, with lifecycle, restore and generation tests.
3. Schedules, timezone and no-clock behavior.
4. Conditional network-only actions with the executor invariant.
5. Variables.
6. Resource scenario and keypad acceptance on both targets.

## 6. Implications

- **RAM:** neutral to negative, as above. No heap in the local path. Fixed-capacity schedule and rule tables. The per-event bound is declared once.
- **Complexity:** lower in the core: unused priority and multi-rule paths are removed, and the duplicate Manual Test plan goes away. New complexity is concentrated in time handling (timezone, DST transitions, midnight wrap) and the decision-class selector.
- **Security:**
  - The allow-only GPIO guarantee stays structural, in the executor.
  - **Schedules make time an authorization input.** LAN NTP is unauthenticated, so a schedule is a policy convenience, not a strong boundary against a network attacker; document it.
  - Deny-path notifications can be triggered by anyone presenting unknown credentials. They are bounded by the existing eight-entry queues, and drops are counted.
- **Verifiability:**
  - The evaluator stays a pure function, so schedule boundaries, DST, no-clock and decision-class matrices are table-driven host tests.
  - A per-event bound of 4 makes plan, report and history checks exhaustive.
  - The physical path needs keypad acceptance once, at the end of Phase B.
- **Maintainability:**
  - One rule class model, one plan path and one bound shared by UI, core, executor and history.
  - Persistence changes once (SKAP v6) with the existing reader pattern.
