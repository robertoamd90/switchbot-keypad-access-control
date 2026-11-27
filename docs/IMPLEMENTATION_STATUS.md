# Implementation status and evidence

## Current scope correction

ADR-019 and V1_RECOVERY_PLAN.md govern new work. Earlier sections below preserve actual historical code/test/build evidence, not current priority or mandatory V1 prerequisites. AP/web/Touch functionality is still missing. Custom auth/owner/encrypted storage/worker are deferred; PR #10 was verified open/unmerged during recovery. No firmware changed or tests/builds rerun for this documentation correction. The latest continuation authorizes subsequent incremental BBB-based implementation/private Git work; it does not authorize publication or hardware flashing.

Updated 2026-11-27. The maintainer authorized autonomous incremental implementation after M0. This is the current record; PHASE0_REPORT.md remains a historical snapshot. Final review items are consolidated in OPEN_QUESTIONS.md.

## Milestone status

| Milestone | Status | Evidence / remaining scope |
| --- | --- | --- |
| M0 | Delivered | Private independent repository, specification, references/provenance, threat model, contracts and roadmap |
| M1 | In progress | Native minimal ESP-IDF composition root, nonsecret config codec, recoverable marker/bank store, NVS adapter, isolated target builds, host tests and private CI configuration. Fixed-code RAM diagnostics console added via audited BBB adaptation; static single-slot authentication worker and internal owner/store coordination added; network/admin, streaming, secure provisioning/remaining secret schemas and BLE role/coexistence spike remain |
| M2 | In progress | Pure target reservation/module declaration validator and SDK capability adapter implemented; templates, persisted module declarations, GPIO application and physical validation remain |
| M3 | Production gate blocked | Protocol authenticity/nonce/tag concerns and authorized evidence unresolved; no protocol implementation |
| M4/M5 | In progress (synthetic core) | Scoped credential registry, validated revisioned RAM policies and deterministic side-effect-free plans. Generic provider executor is implemented/tested; learning, persistence, dispatcher, native providers and runtime integration remain |
| M6–M9 | Not implemented | Planned in ROADMAP.md |

## First foundation increment

Objective: reproducible development SDK/SoC builds and safe nonsecret persistence with no actuation. New code is independent GPL-3.0-only material, documented in PROVENANCE.md. ADR-009/010 describe scope/baseline and persistence semantics.

Actual validation on macOS arm64:

- `scripts/test-host.sh`: PASS, 2/2 CTest suites using AppleClang 21, strict warning-as-error checks, AddressSanitizer and UndefinedBehaviorSanitizer. Includes all truncated input lengths for the sample, one-byte corruption at each position, version/target mismatch, canonical fields and bounds, pin/name conflicts, both staged write failure boundaries, post-commit error, readback corruption, stale generation and refusal to revive damaged committed data.
- `. /private/tmp/skac-idf-v6.0.3/export.sh` then `scripts/build.sh esp32`: PASS, minimal dependency build, app image `0x1fd60` bytes (130400), development app slot `0x1e0000` bytes.
- Same SDK, `scripts/build.sh esp32c3`: PASS, app image `0x1fdb0` bytes (130480), same development app slot.
- SDK checkout verified at `76f5dedd9950a3012fee8fb7d5586df21fc67802`; compiler family esp-15.2.0_20251204. Missing official OpenOCD/ROM tool versions were installed without removing existing tools. The build configurator required sandbox escalation for a process-table read; no source workaround weakened checks.

The final minimal builds were rerun after enabling ESP-IDF MINIMAL_BUILD; image sizes above refer to that final configuration. No unrelated reruns were used to imply broader coverage. Hosted private CI run [46045105484](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46045105484) passed all three jobs: host sanitizer tests and ESP32/C3 builds for commit `369d20660947c029881f6f16e150b440b5075787`.

## Limits

No network listener, BLE stack, ownership provisioning or GPIO activation exists yet. An initial protected owner-store adapter now exists; generic unprotected devices cannot use it. The local policy planner is implemented separately and is not connected to runtime events or outputs. Startup reads nonsecret config, validates hardware, runs fixed diagnostics/primitive self-checks and creates an empty blocked auth worker, leaving all outputs disabled; missing state uses an unassigned in-memory default, corrupt state refuses recovery-by-erase. Structural config validity is not electrical pin safety. Physical power-cut behavior, hardware support, timing/heap margins, radio compatibility and OTA recovery: NOT RUN. A serial device was observed but not identified, opened or flashed.

## Hardware validation increment

Objective: reject unsafe assignments before any GPIO writer exists. Added skac_hardware with mandatory conservative target reservations, input/output capability checks, optional LED/button handling, module-confirmation gate and extra peripheral reservations. Native masks come from the selected IDF SoC; no board firmware profiles or arbitrary first-boot assignments. Startup refuses assigned hardware until a module declaration is available; a generic unassigned config remains valid.

Host sanitizer validation now passes 3/3 suites (config/store/hardware), including module uncertainty, memory/strap/debug/USB/console conflicts, input-only output rejection, target mismatch and invalid policy. Final native builds passed after the include correction: ESP32 app `0x1ffc0` bytes (131008), ESP32-C3 app `0x20020` bytes (131104). Physical measurements remain NOT RUN. An initial ESP32 compilation exposed a missing esp_bit_defs.h dependency of SDK capability macros; the explicit include was corrected, with no hard-coded replacement capability mask.

## Local credential/rule core increment

Objective: independent default-deny policy planning against synthetic internal verification envelopes, not a protocol or physical-access implementation. See ACCESS_CORE.md and ADR-011 for the model and boundaries.

`skac_access` now scopes references by keypad/pairing generation/method, validates/copies bounded RAM policies with expected revisions, resets mappings on re-pairing and produces ordered version-bound action plans. Unknown/disabled/unverified/stale events deny with no retained actions. Internally verified denied events are consumed, so later configuration cannot replay them. Matching rules cannot issue multiple commands to one output. No GPIO/MQTT/storage or network calls exist in this component.

Actual host result: 4/4 CTest suites pass under ASan/UBSan and strict warnings; policy tests include negative evidence/freshness/reset/conflict cases, explicit Lock and maximum 128-action ordering. On host, core state is 12896 bytes and maximum plan is 2096 bytes; this is not an embedded runtime budget measurement. Final ESP32 and ESP32-C3 compilations pass with the skac_access component built. App images remain 131008/131104 bytes because no production event source invokes the planner yet; linker removal of unused code is not runtime integration evidence. No production protocol adapter can currently mint accepted verification envelopes. Policy persistence, learning, dispatcher, physical execution and authenticated UI remain unimplemented.

Hosted CI for GPIO increment [46045773750](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46045773750) passed host and both targets; PR #2 was integrated after those checks.

## Generic action executor increment

Objective: bounded GPIO-first execution semantics and independent MQTT enqueue through injected internal providers, with no native hardware/network adapter or runtime activation. See ACTION_EXECUTION.md and ADR-012.

Added complete plan prevalidation, consumed-plan sequence tracking, policy/hardware generation checks, explicit arm/disarm, inactive initialization, non-extending pulses and periodic expiry. Ambiguous driver errors latch a fault, stop subsequent GPIO and attempt safe shutdown; later recovery does not re-arm automatically. Reconfiguration rejects stale policy revisions, decreasing hardware generations and changed hardware hidden under an unchanged generation. MQTT drops do not fault local execution.

Actual host result: 5/5 CTest suites pass with ASan/UBSan/strict warnings. New fake-clock/provider cases cover offline ordering, no partial admission, deadlines/retrigger, stale/duplicate input, overflow, driver failures and recovery. Host linkage now links each test only to its own component to remove duplicate-library warnings. Final ESP32/C3 compilations pass with the executor component built; app images remain 131008/131104 bytes because no runtime owner invokes it yet. This is compile coverage, not physical/output integration. Physical GPIO/pulses/broker/outage and watchdog behavior remain NOT RUN. No executor is instantiated at boot.

Hosted CI for the policy increment [46046871064](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46046871064) passed host and both targets; PR #3 was integrated after those checks.

## Audited BBB diagnostic ring adaptation

Objective: reuse the licensed bounded console ring while removing an unsafe broad log-capture boundary. Source/header audit and notices are in THIRD_PARTY_NOTICES.md and P-012. Fixed-code messages with monotonic metadata cannot accept arbitrary secrets or raw protocol text; no global SDK vprintf hook is installed. Boot status now records reviewed diagnostic codes. RAM retention is 48 lines of 160 bytes; reads are capped at eight records per critical section, with uint64 sequence/gap handling. Access history and HTTP/SSE remain separate/unimplemented.

Actual host result: 6/6 CTest suites pass with ASan/UBSan and strict warnings, including eviction/cursor and four-producer console tests. Final native builds pass: ESP32 app 0x202a0 bytes (131744), ESP32-C3 app 0x20180 bytes (131456). The diagnostic component is actually called for fixed boot status, unlike the still-uninvoked policy/executor components. Concurrent host execution is not a native timing/interrupt or complete race/privacy assessment. No hardware/SSE or network service was activated.

Hosted CI for the executor increment [46047817073](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46047817073) passed host and both targets; PR #4 was integrated after those checks.

Hosted CI for the audited console increment [46048572338](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46048572338) passed host and both targets; PR #5 was integrated after those checks.

## Next M1 security scope

ADMIN_SECURITY_DESIGN.md records a concrete proposed ownership/HTTPS/session/entropy design grounded in pinned SDK source and current primary OWASP/Espressif documentation. It creates no endpoint or secret. Those state/crypto boundaries and initial protected owner coordination are now implemented; next work is native worker/entropy and authenticated transport integration; certificate trust UX, native timing/entropy, storage key protection and physical recovery remain final-review/validation items.

## Real pinned cryptographic primitives

Implemented skac_crypto using PSA SHA256/PBKDF2-HMAC-SHA256, library comparison/zeroization, strict input/work bounds and cleanup on errors. The external SDK submodule is pinned separately for reproducible host tests; both existing-SDK and cache-fetch paths have been exercised. Host minimal symmetric configuration is deliberate and distinct from native IDF drivers. The main startup now owns a temporary documented entropy window, initializes PSA and calls lightweight known-answer checks, always closes the window and stops on failure. It generates no account/key/token and does not claim a post-window entropy adapter.

Host tests use actual crypto, including RFC7914 vector prefixes, not crypto doubles. Final host result: 7/7 CTest suites pass with ASan/UBSan, including the selected external crypto targets, using the verified cache-fetch source. Native ESP32/C3 builds and linkage pass: app images 0x347f0 (215024) and 0x36a90 (223888) bytes respectively. No native startup check, radio entropy quality, physical random measurements or password work-factor timing was run on hardware. No account/session/secret store or web listener is implemented by this increment. Source/licenses and limits: CRYPTO_BACKEND.md, P-013 and THIRD_PARTY_NOTICES.md.

## Internal owner/password/session core

Implemented skac_auth with closed initialization, strict bounded UTF-8 password objects, sensitive versioned salted owner records, one completion-owned worker reservation, current-generation verifier comparison and bounded RAM sessions. Workers receive salt/cost only, never the expected verifier. Timeout/revocation does not free a running worker slot. Bearer hashes, session CSRF nonce, explicit read/change grants, idle/absolute expiry, rate limits, overflow/clock/RNG failure handling and destructive transient cleanup are implemented; no owner or session is initialized at firmware boot.

Actual initial host validation passes 8/8 CTest suites with ASan/UBSan and strict warnings. Auth tests include actual record creation and actual correct/wrong worker derivations at 600000 iterations; session-state fixtures reuse a known derived result explicitly and are not crypto tests. Final reload/zero/collision/worker-ACK cases pass: 8/8 host suites (auth suite about 51 seconds with instrumented real KDFs). ESP32/C3 compilations pass with skac_auth built; app images remain 215024/223888 bytes because session/worker APIs are not initialized or invoked at boot. This is compile coverage, not runtime admin integration. No HTTP/HTTPS endpoint, protected persistence, native CSPRNG adapter or worker task is implemented by this increment. Native timing/entropy/lock/physical tests remain NOT RUN. See AUTHENTICATION.md and ADR-015.

Hosted CI [46051167518](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46051167518) passed the PSA backend host/ESP32/C3 jobs; PR #6 was integrated after those checks.

Hosted CI [46053313369](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46053313369) passed all host/ESP32/C3 jobs for owner/session commit `0675307`; PR #7 was integrated after those checks.

## Protected owner persistence increment

Objective: retain a typed owner record only behind an explicit protection boundary; distinguish absent/corrupt state without reopening ownership. Added skac_owner_store canonical single-blob encoding, KDF/version checks, generation CAS, constant-time library readback comparison, failure cleanup and pre-IO protection checks. Native startup requires existing flash encryption/protected NVS keys and exclusively opens the secrets partition securely; it generates no keys, erases nothing and programs no eFuses. The boot path only loads/wipes a record and keeps administration closed. Other secrets and the authorized ownership/auth coordinator are not implemented.

Actual host result: 9/9 CTest suites pass with ASan/UBSan and strict warnings. New tests exercise every truncated length/changed byte, valid-CRC invalid canonical/KDF fields, zero sensitive fields, missing/unprotected state, stale generations, pre/post-commit faults, lost protection and readback mismatch. Protection/storage providers are fakes, not native crypto or power-cut evidence. Actual KDF/auth tests remain enabled (about 63 seconds while both cold native builds ran concurrently).

Final pinned ESP32/C3 builds pass on the new 4m-dev-v2 profile: app images 0x35410 (218128) and 0x375f0 (226800) bytes, each fitting a 0x1d0000 app slot. The native guarded probe is called and the SDK encrypted partition/key-read APIs link with the unchanged non-provisioning development security defaults. The build wrapper now isolates cached sdkconfig by profile to avoid retaining an obsolete partition path. Layout v1 cannot OTA to v2; no hardware was flashed and no existing deployment was migrated.

Native encrypted reads/writes, key loss, physical power cuts/GC/full NVS, entropy/key provisioning, session-revocation/crash coordination, hardware security profile and physical rollback threats remain NOT RUN/unresolved. See PROTECTED_STORAGE.md, ADR-016 and R14. No network/admin service or runtime access action is enabled by this increment.

## Owner/session persistence coordination

Implemented skac_owner_admin inside the existing store component: one internal auth/store owner, explicit revoke-before-reload, privately tracked durable generation, fresh CHANGE-grant revalidation before replacement, revoke-before-IO, candidate wiping and closed ambiguous failures. Success installs the checked record with all sessions revoked; an existing worker remains reserved/expired until its actual completion. Missing state never authorizes claiming. No runtime coordinator is initialized at boot.

Actual validation: 10/10 host CTest suites pass under ASan/UBSan/strict warnings (auth suite about 51 seconds); added owner_admin cases pass again after adding post-write protection/readback fault cases. Tests combine the real auth/store code with synthetic records, completion and atomic storage; they do not repeat/claim derivation, native encryption or power-cut evidence. Host coordinator state is 608 bytes. Pinned native ESP32/C3 compilations pass, app images remain 218128/226800 bytes because the coordinator is compiled but not instantiated by main. No additional runtime task/heap allocation or hardware operation is introduced.

Remaining: actual single KDF worker/queue, session-bound/expiring staged password records, trusted fresh commit request, native CSPRNG/HTTPS/ownership composition, physical crash and lock/timing tests. See ADR-017, P-016, R15. This is not an implemented end-to-end password-change interface.

Hosted CI [46054899540](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46054899540) passed host and both target jobs for storage commit `d2b0dc805b11316802fceb71a735626a6981668e`; PR #8 was integrated after those checks.

Hosted CI [46055762128](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46055762128) passed host and both target jobs for coordination head `1783e30fb957c50f60a8a88528f2c5f67ec07adb`; PR #9 was integrated after those checks.

## Static native authentication worker

Implemented a firmware-lifetime static FreeRTOS task with one request and one result item, exclusive owner admission through result collection, consumed caller/backing-buffer cleanup, actual existing KDF execution and nonblocking polling. Disconnect/timeout cannot cancel/free running work. Queue/startup failures and mismatched completion IDs close the adapter; cross-task fault reporting is atomic. Boot creates the worker blocked after the primitive check; no request, account/session, listener, flash write or GPIO action is added. See AUTH_WORKER.md/ADR-018.

Resource evidence from native ELF symbols: 8192-byte task stack; request backing buffer 192 bytes; result backing buffer 56 bytes; two queue controls of 84 bytes each. Task control is 100 bytes on ESP32 and 96 on C3. Those named static buffers/controls total 8708/8704 bytes, excluding small handles/state/alignment and crypto-library resources. This is linked static size, not measured stack/heap high-water or a runtime latency result.

Native scheduling, watchdog/priority behavior, KDF duration/crypto lock contention and real FreeRTOS execution remain NOT RUN. The host task/queue shim is test-only; native entropy, live owner polling/facade and session-bound password candidate workflow remain incomplete. No hardware was opened, flashed or provisioned. R16 records final-review items.

Actual worker validation: scripts/test-host.sh passed 16/16 CTest cases under ASan/UBSan and strict warnings (about 88 seconds, including two real worker KDFs and the separate real-auth KDF tests). After clarifying start's error status for an already-faulted worker, the two queue-fault cases passed again with the rebuilt final adapter. Startup input/output/task creation failures, runtime queue faults, queued/uncollected admission, caller/consumed-buffer cleanup, independently computed public-fixture output, late revoked/timed-out completion and mismatched IDs are covered. The initial host build rejected a string-literal assertion under strict warnings; it was corrected without relaxing warnings.

Final pinned ESP32/C3 builds pass with the worker start call linked: app images 0x35990 (219536) and 0x37cc0 (228544) bytes, each in a 0x1d0000 slot. Native compile/link and ELF size inspection are not evidence of executed startup, FreeRTOS scheduling or cryptographic performance. Markdown links, mandatory acknowledgement preservation and whitespace checks pass.
