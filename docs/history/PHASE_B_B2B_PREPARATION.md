# Phase B increment B2b — technical preparation (2026-12-06)

> **Superseded on 2026-12-06 by [ADR-042](../DECISIONS.md#adr-042--no-backward-compatibility-before-the-first-public-release).** B2b is dropped. Its fields land with B3 and B4, one format at a time, with no compatibility between development builds. The compatibility, migration, rollback, storage-lock and capability-gate parts below (F1–F3, DEC-1 to DEC-4, sections 4, 8 and 9) no longer apply. The resource measurements still apply: format sizes, per-feature RAM, the C3 peaks and F5. The reference fixture and `test_skap_compat` were removed; they remain in Git at `4731187`.

**Status:** proposal ready for review. **B2b is not authorized:** no firmware, codec or feature change was made. This document, the evidence in [evidence/phase-b-b2b-prep](../evidence/phase-b-b2b-prep/measurements.json) and the preparatory tests are the whole output.

**Baseline:** tag `phase-b-b2a` (`de28749`), accepted 2026-12-05. Images `0a425c061df1` (ESP32) and `605f7d362408` (C3).

**Inputs:**
- [PHASE_B_DESIGN.md](../PHASE_B_DESIGN.md) sections 2, 7 and 10, and [ADR-041](../DECISIONS.md#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract).
- B1 and B2a evidence.
- A code review of every SKAP producer and consumer: codec, NVS banks, edit, snapshot, restore, backup export, web UI and JSON restore.

**Method:** AGENTS.md "Resource-aware increments". Only measured savings are counted. Numbers come from the production codec on the host, the target compilers and the B2a map files; estimates are labeled as such.

## 1. Summary

**Recommendation:** B2b is sustainable, provided it is narrowed as proposed here.

| | B2b as narrowed here | Phase B once schedules and conditions are stored (B3/B4) |
| --- | --- | --- |
| Static RAM | **0 B** (target; per-rule fields fit the padding) | +296 B (schedule table) |
| Heap | none | +296 B per dense candidate; up to +874 B (C3) / +1,130 B (ESP32) in the snapshot path at full profile |
| NVS | none (B2b never writes v6) | up to +13 / +17 entries per bank |
| Flash | about +1–1.5 KB (estimate, to measure) | B3/B4 own budgets |
| Persisted bytes | identical to B2a (v2/v4/v5 golden digests) | v6 only when a Phase B field is used |

**What B2b contains:**
- the v6 reader;
- the per-rule fields;
- a fail-closed capability gate that refuses any profile needing semantics the evaluator does not implement yet;
- the UI's v6 labels;
- optionally, a storage lock (decision DEC-2).

**Why it should land before B3:**
- B2b is the first image that recognizes v6 without being able to write it.
- Once it is installed, rolling back from B3 or B4 to it fails closed and keeps the newer profile.
- Rolling back to B2a or older also fails closed, but the first edit made there overwrites the newer profile (finding F1).

**Three new findings change the earlier design (section 2):**
- the rollback overwrite hazard;
- the UI's own v1–v5 version gate;
- the JSON schema-4 reader ignoring unknown members.

**Four decisions need the maintainer (section 11):**
- DEC-1: budget accounting;
- DEC-2: storage lock;
- DEC-3: where the schedule table is introduced;
- DEC-4: the rollback policy for images before B2b.

## 2. Findings from the code review

**F1 — Rollback overwrite hazard (images up to `phase-b-b2a`; from code reading, to be reproduced by the B2b lock test).**
- An older image refuses a v6 bank at boot: `storage_error`, empty policy, outputs inactive, banks untouched. Nothing persists automatically.
  - `persist_profile` is reached only from `commit_candidate` and `change_settings`, that is from edits, restores and keypad removal.
  - Keypad reconciliation at boot changes RAM only.
- Edits are not refused while `storage_error` is set, however.
  - The first edit writes the empty policy plus the edit into the inactive bank and moves the manifest.
  - The v6 bank becomes inactive, and the next save reclaims it.
- This cannot be changed in images already built. Mitigations:
  - for future images, the storage lock (DEC-2);
  - for existing images, the downgrade procedure (section 8).

**F2 — The web UI has its own SKAP version gate.**
- `index.html`: the settings export refuses `bytes[4] > 5`, and settings-file validation accepts only `skac-compact-v[1-5]-base64`.
- B2b must extend both to 6.
- Today's UI refuses v6 settings files cleanly, now covered by `tests/browser/lifecycle.mjs`.

**F3 — Readable JSON backups.**
- The schema-4 restore ignores unknown top-level members. Verified in `test_skap_compat.c`: a `schedules` member is accepted and dropped.
- Schema 5 is refused.
- Requirement for B3/B4: any readable export that contains a Phase B field must use schema 5. Otherwise an older image would restore the profile *without its restrictions*, which fails open.

**F4 — Budget reservation.**
- `access_persist_admit` reserves the legacy worst case (ESP32 22,573 B of the 24,576 B cap). This leaves 2,003 B for HTTP request details beyond the MQTT-sized slots.
- Reserving the v6 worst case (545 B) for every profile would cut that to 1,458 B, a capacity reduction for profiles that never use Phase B (DEC-1).

**F5 — Snapshot path at full profile, already present (not caused by B2b).**
- A full ESP32 profile needs about 49.0 KB of free, possibly scattered heap for two snapshots plus the chunk. The ESP32 idle free heap is about 48 KB.
- The snapshot path runs for a full profile only when the largest free block is below the 25.5 KB dense candidate. On a fragmented ESP32 a full-profile edit is then refused with "Not enough memory to prepare configuration", with no loss: the live and stored profiles are unchanged.
- On the C3 the path needs about 33.7 KB against about 46 KB free at save time.
- The bench never reached this path (B2a evidence).
- Recorded as a residual, not a B2b regression.

## 3. SKAP v6 format (proposal)

v6 is v5 followed by one Phase B extension, then the CRC. The layout is frozen as test-only code in `tests/host/skap_v6_reference.h` (proposed, never committed):

```
v5 layout unchanged (header, revision, board, outputs, devices, actions, credentials, rules)
u8 schedule_count                       0..4
  per schedule: u8 id (1..4, ascending) | u8 len (1..47) + name | u8 window_count (1..4)
    per window: u8 days (bit0 Mon..bit6 Sun, nonzero, bit7 zero) | u16 start | u16 end
                start, end < 1440 minutes, end != start; end < start crosses midnight (start day)
per rule, in rule-section order:
  u8 schedule                           0 = always, else a present schedule id
  u8 conditions                         2 bits per action slot j at bit 2j: 0 OK, 1 KO, 2 ALWAYS;
                                        value 3 and slots >= action_count must be zero
CRC32 (unchanged algorithm)
```

**Properties:**
- **Cumulative versions.**
  - v6 implies the v5 action semantics (escape modes).
  - Readers accept v1–v6, and the v1–v5 parsing paths are not touched.
  - The extension is a single block, read under `version >= 6`.
- **Minimum-version writer.**
  - v6 is written only if `schedule_count > 0`, or some rule has a nonzero schedule or conditions byte.
  - Every existing profile stays v2/v4/v5, byte-identical: the golden digests for v2, v4 and v5 are now all recorded and the v4 digest was recomputed from the `phase-b-b1` encoder.
- **Defaults are zero.** A zero byte means "always" and "OK", which is today's behavior, so zero-initialized memory is safe.
- **Stable schedule IDs.** Schedules are addressed by ID 1–4, not by position. Deleting an unreferenced schedule renumbers nothing, and deleting a referenced one is refused (D4).
- **Size:**
  - extension worst case: 1 + 4 × 70 = 281 B for the table, plus 2 B per rule;
  - ESP32 (132 rules): +545 B, worst-case v6 23,118 B, 1,458 B under the unchanged 24 KiB cap;
  - C3 (68 rules): +417 B, worst case 15,630 B;
  - the cap, the chunking (12 / 8 chunks) and the manifest are unchanged.
- **Reference fixture:**
  - maximum ESP32 profile as v5, plus four full schedules and a schedule and conditions byte for every rule: 23,118 B, FNV-1a `0xdde613a7f9540454`;
  - the B2b–B4 encoder must reproduce these bytes exactly, and the decoder must recover every field.

## 4. Compatibility matrix

| Profile in NVS or backup | Image ≤ `phase-b-b2a` | B2b (gate: nothing supported) | B3 (schedules) | B4+ (schedules, conditions) |
| --- | --- | --- | --- | --- |
| SKAP v1–v5 | loads | loads, same bytes on save | loads | loads |
| v6, schedules only | refused: `storage_error`, fail-closed; F1 hazard on edit | refused as *unsupported*, fail-closed; lock (DEC-2) | loads | loads |
| v6 with conditions | same | same | refused as unsupported | loads |
| v7+ | refused (version) | refused as newer, lock | same | same |
| `.skac` upload v6 | validate refuses, no write | validate refuses with a clear reason | per the gate | per the gate |
| Settings file v6 (UI) | UI refuses before any request (tested) | accepted label, firmware gate decides | same | same |
| Readable JSON schema 5 | refused (tested) | refused until B3/B4 export it | B3 accepts | B4 accepts |

**Refusal of the exact v6 bytes by the released reader** is recorded now:
- `tests/host/test_skap_compat.c` runs at `8c8e404` against the unchanged `phase-b-b2a` decoder.
- The reference bytes are locked by their digest, so the result remains valid evidence once the decoder changes in B2b. No old-codec copy needs to be vendored.
- The same test shows that a v5 header followed by the extension is refused (trailing bytes are never ignored), as are versions 0, 7 and 255.
- In every refused case the destination is left as an empty policy.

## 5. Resource cost

**Static RAM.**
- **Rule record:** `schedule` and `conditions` take 2 of the 3 padding bytes. The record stays 48 B, checked with both target compilers (`_Static_assert`).
- **Schedule table**, when stored:
  - core: 4 × 26 B (window count plus 4 × {u16 start, u16 end, u8 days}) = 104 B;
  - names in `access_settings_t`, like action names: 4 × 48 B = 192 B;
  - total +296 B, on one static instance (`app.settings`) and in every heap candidate.
- **Proposed placement (DEC-3):** store the table in B3, where the evaluator uses it.
  - B2b parses a v6 table into a stack-local scratch entry only to refuse it, so B2b's static target is 0 B.
  - The design's earlier wording ("schedule table in v6", B2b) is kept for the format, not for the storage.

**Heap (transient)**, with the table stored (B3 onwards):

| Path | ESP32 | C3 |
| --- | --- | --- |
| Dense edit candidate (`sizeof(access_settings_t)`) plus 2 KiB chunk | 25,552 → 25,848 B (+296) | 16,848 → 17,144 B (+296) |
| Dense margin at save (B2a probe: lowest largest block 27,648 / 21,504 B) | 2,096 → 1,800 B | 4,656 → 4,360 B |
| Snapshot path: two images plus chunk, full profile (estimate: 12 B header and about 8 B allocator overhead per 512 B block) | 48,994 → 50,124 B (+1,130, only for v6 profiles) | 33,674 → 34,548 B (+874, only for v6 profiles) |
| `.skac` restore and validate candidate (`calloc`) | +296 | +296 |
| JSON restore second profile, configuration JSON export | +296 each | +296 each |
| Backup export (fixed 2 KiB window, re-encoding passes) | 0 B; 12 passes before and after | 0 B; 8 passes |
| Boot load (2 KiB chunk, decode into the static profile) | 0 B | 0 B |

- B2b itself adds no heap. A v5 profile under B3/B4 pays only the +296 B candidate.
- The snapshot-path increase applies only to profiles that use Phase B fields.
- On the ESP32 the snapshot path at full profile is already beyond the available heap (F5).

**Stack.**
- The v6 block adds a loop and at most a 26 B scratch entry to `decode_stream_internal` and `encode_stream`. They run on the `httpd` task (edit, restore, backup) and at startup.
- Budget: ≤ +32 B per frame, measured with `-fstack-usage` against the B2a frames. The `local-access` task is not involved.

**Flash.**
- About +1–1.5 KB of code (codec block, gate, lock, UI). This is an estimate to be measured.
- Headroom in the 1,900,544 B application partition: 532,336 B (ESP32), 445,712 B (C3).

**NVS** (`config` partition, 2,016 entries, two banks):
- B2b writes no v6, so there is no change.
- A full v6 profile still fits 12 / 8 chunks. Each bank needs +17 entries (ESP32) or +13 (C3).
- The history gate reserves two banks, so 64/128-record retention needs +34 / +26 entries, equal to 3.4 / 2.6 history records, on full profiles only.

## 6. Resource coverage (measured savings only)

| Against the ADR-040 closure `af36917` | ESP32 | C3 |
| --- | ---: | ---: |
| Measured static savings B1 + B2a | −1,824 B | −1,312 B |
| B2b (this proposal) | 0 B | 0 B |
| Schedule table (B3, if DEC-3 is accepted) | +296 B | +296 B |
| Timezone and decision/reason bytes (B3/B5 design estimates, not savings) | ≈ +164 B | ≈ +164 B |
| **Net after B5 (budget: ≤ 0 B)** | **≈ −1,364 B** | **≈ −852 B** |

**Transient peaks:**
- The +296 B candidate growth is covered by the measured idle-heap gain: B2a alone +1,134 B (ESP32) and +428 B (C3).
- The C3 snapshot-path growth for a full v6 profile is +874 B on top of +296 B static. This is about 1.2 KB of the 1.3 KB measured C3 saving: covered, with little margin, and only on that path and only for full Phase B profiles.

**Not affected:**
- R1, the TLS-window transients: no codec work runs while the TLS gate refuses edits.
- R2 and R5.

## 7. Saves, snapshots, backup and restore peaks: C3 focus

- **Dense path.** It stays the normal path for full profiles. The B2a probe never fell below 21,504 B at save time against a candidate of 16,848 B, rising to 17,144 B under B3.
- **Snapshot path:**
  - small profiles: unchanged;
  - full v6 profiles (B3/B4): about 34.5 KB in 512 B pieces, against about 46 KB free at save;
  - not verified on hardware: the bench never fragmented enough;
  - B2b adds a host test with allocation-failure injection on a v6 image, reusing `access_snapshot` fault hooks: refusal, no write, intact live profile.
- **Restore** (`/api/access/backup`): one candidate plus streaming reads. A v6 backup on an image that does not support it is refused by decode or gate before any write (validate-only path).
- **Backup export:** fixed window, no profile-sized allocation, independent of the version.

## 8. Migration and rollback

- **No forced migration.** Profiles keep their version until a Phase B field is set. The first save of an unchanged profile writes the same bytes.
- **Rolling forward** B2a → B2b → B3 → B4 needs no conversion.
- **Rolling back:**
  - **v2/v4/v5 profile:** safe to any image.
  - **v6 profile:**
    - to B2b or later, it fails closed, keeps the profile and (DEC-2) locks edits;
    - to `phase-b-b2a` or older, it fails closed, but the first edit overwrites the profile (F1).
- **Downgrade procedure (documented in B2b, shown in the UI's firmware page in B3):**
  1. Export a `.skac` backup.
  2. Remove schedules and set all conditions to OK, so the next save writes v5.
  3. Install the older image.
  4. To return, reinstall the newer image and restore the backup.
- **Bench rollback test (B2b acceptance):**
  - application-only OTA B2a → B2b → B2a → B2b on both boards;
  - manifest generation, bank and size checked unchanged by `scripts/s0-scenario.py verify` and by status (`storage_bytes`, revision);
  - no v6 is involved, because B2b writes none.

## 9. Preventing activation of unsupported restrictions

**Design.**
- One capability definition in `skac_access.h` (for example `SKAC_EVALUATOR_SCHEDULES`, `SKAC_EVALUATOR_CONDITIONS`, both 0 in B2b) is read by:
  - the evaluator, which only implements what it declares;
  - `access_settings_validate`, which refuses any profile with schedules, nonzero rule schedules or non-OK conditions that its image does not support.

**Why validation is the right place.**
- Every activation goes through it: boot decode, edits, `.skac` and JSON restores, and snapshot images.
- A refused profile is never applied:
  - at boot: `storage_error`, empty policy, outputs inactive;
  - for edits and restores: a refusal with "This profile uses access schedules or conditions that this firmware does not support", and nothing written.

**Fail-closed, never ignore.**
- A schedule is a restriction: an image that ignored it would grant access outside the schedule.
- Conditions are refused alike for consistency, although ignoring them would only suppress KO actions.

**Tests (B2b):**
- the gate rejects each unsupported field alone and combined, at decode, edit, restore and boot fake;
- the reference fixture is refused as unsupported (not corrupt) with the gate closed, and decodes field by field with test-only flags open;
- the encoder reproduces the reference digest.

## 10. Simplifications considered

| | Option | Choice |
| --- | --- | --- |
| S1 | v6 as v5 plus one trailing extension, instead of fields interleaved in each rule record | **Adopted.** No v1–v5 path changes, one guarded block per direction |
| S2 | One v6 for schedules and conditions, instead of v6 plus v7 | **Adopted.** One format change, one rollback boundary |
| S3 | Fail-closed gate, instead of decoding and ignoring unsupported fields | **Adopted.** Ignoring a schedule fails open |
| S4 | Minimum-version writer | **Adopted.** Existing profiles stay byte-identical |
| S5 | Charge v6 bytes in the budget only when present, instead of reserving the worst case for every profile | **Recommended** (DEC-1). Keeps today's 2,003 B HTTP headroom on the ESP32 |
| S6 | Schedule table storage in B3, not B2b | **Recommended** (DEC-3). B2b static cost 0 B |
| S7 | Merge B2b into B3/B4 | Rejected. Larger increment, and no image that recognizes v6 before images write it |
| S8 | Pack schedule and conditions into one byte | Rejected. 3 + 8 bits do not fit, and padding is free |
| S9 | Storage lock | **Recommended** (DEC-2). About 30 lines, prevents F1 in every future rollback |
| S10 | Shorter schedule names (23 instead of 47 B) | Available lever: −96 B static and −96 B wire. Not proposed: D4 fixed 47 B |

## 11. Decisions for the maintainer

| ID | Question | Recommendation |
| --- | --- | --- |
| DEC-1 | Budget accounting of v6 bytes | Charge them only when present (S5). Existing profiles keep their headroom. A near-full ESP32 profile may be refused when adding schedules, with the existing budget message |
| DEC-2 | Storage lock in B2b and later: refuse edits while the stored profile is newer or unsupported, offer an explicit confirmed "discard stored profile", and show the reason in status and UI | Adopt. It is a small functional addition and prevents F1 for all future rollbacks |
| DEC-3 | Schedule table storage in B2b or B3 | B3 (S6). B2b static 0 B |
| DEC-4 | Rollback to images ≤ `phase-b-b2a` after v6 is in use | Accept as documented. Use the downgrade procedure, and the bench must not roll back below B2b once B3 writes v6 |

**Requirement, not a decision (F3):** readable JSON exports containing Phase B fields use schema 5, from B3/B4. The test exists now.

## 12. Tests, intermediate checks and stop conditions

**Ready now (no firmware change):**

| Test | What it fixes |
| --- | --- |
| `tests/host/test_rule_golden.c` | v2, v4 and v5 digests from the `phase-b-b1` encoder. The v4 digest is new and was recomputed identically from the `phase-b-b1` sources |
| `tests/host/skap_v6_reference.h` | The proposed v6 layout, independent of the codec |
| `tests/host/test_skap_compat.c` | Behavior of the released reader (`8c8e404`, `phase-b-b2a` codec):<br>• refuses reference v6, minimal v6, v5 plus trailer, and v0/v7/v255, leaving an empty policy;<br>• ESP32 worst-case v6 fits the cap with 1,458 B to spare;<br>• JSON schema 5 refused, unknown schema-4 members ignored (F3) |
| `tests/browser/lifecycle.mjs` | The released UI refuses v6/v7 settings files and a v6 profile under a v5 label |

Host suite 79/79 and the browser lifecycle PASS, run locally.

**B2b, when authorized:**
- the compatibility test flips to "v6 refused as unsupported" and gets field-by-field decode with test flags;
- the encoder reproduces the reference digest;
- gate matrix tests and a storage-lock test (if DEC-2);
- snapshot fault injection on v6;
- the UI test flips for v6 and keeps the v7 refusal;
- golden v2/v4/v5 unchanged.

**Intermediate checks after each commit:**
- host suite;
- ELF/map static delta on both targets (`idf.py size`, map symbols);
- `-fstack-usage` for the codec frames;
- `scripts/local-ci.sh core` before the bench step.

**Bench (application-only OTA, after authorization):**
- profile `verify` across B2a → B2b → B2a → B2b;
- the balanced A/B realistic profile, 4 + 4 runs per board, as in B2a;
- the 20-save series with the 1 Hz timeline on the C3;
- no synthetic item left, configuration restored.

**Stop conditions:**
- static delta above +64 B on either target (B2b target 0 B);
- any golden digest change;
- flash above +4 KB;
- a codec frame above +32 B;
- idle heap median below B2a by more than 256 B;
- any refused or failed save in the series, or a new allocation failure;
- `verify` mismatch after any OTA;
- the gate admitting a profile it should refuse.

On any of these: stop and report, with no compensation by capacity or SDK changes.

## 13. Operational plan (ready for authorization)

| Step | Commit | Verification |
| --- | --- | --- |
| 1 | Rule fields `schedule` and `conditions` in padding, capability flags at 0, validation gate. No codec change, so profiles cannot hold them yet | Host suite, golden digests, ELF delta 0 B |
| 2 | v6 reader: parse the extension, refuse with the "unsupported" reason under the gate; v6 writer for rule bytes, used only by host tests with flags open; S5 budget | Compatibility flip, reference decode and digest, fault injection, ELF/stack delta |
| 3 | Storage lock and status reason (if DEC-2); UI labels v6, export gate 6, lock message | Host lock tests, browser lifecycle, local CI core |
| 4 | Docs: API_CONTRACTS SKAP section, PHASE_B_DESIGN B2b row, downgrade procedure | Link and diff checks |
| 5 | Bench: OTA sequence, `verify`, A/B, C3 save series | Evidence in `docs/evidence/phase-b-b2b/`, checkpoint for maintainer review |

- About one working session plus about 3 h of bench time.
- No GitHub Actions minutes until a significant checkpoint, per the CI policy.
