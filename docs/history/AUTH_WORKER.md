# Native bounded authentication worker

> Deferred/excluded from default V1 under ADR-019. PR #10 is open/unmerged at review; its code/tests remain preserved. The worker is not the next V1 merge or a prerequisite to AP/web; integration paragraphs below are historical, not active instructions.

Status: implemented static FreeRTOS adapter and boot composition; native scheduling/performance/hardware execution unvalidated. This is not an authentication listener or complete administration service. See AUTHENTICATION.md for password/session policy and CRYPTO_BACKEND.md for actual primitive/native RNG limits.

## Ownership and resource bounds

One firmware-lifetime singleton, one low-priority task, a one-item request queue and a one-item result queue. Only one administration owner may call start/submit/take. No ISR/local-access-task caller, concurrent HTTP handler use, reset/delete/cancel API or per-request task is permitted. Timeout, revocation and client disconnection never release the worker's slot. Queued, executing and uncollected work all occupy the same slot. A blocked owner cannot accumulate more derivations.

The native adapter uses a static 8192-byte task stack, static task/queue controls and fixed message buffers. The crypto library may use its own bounded operation resources; static task creation does not prove zero heap use inside crypto. Stack/priority are development hypotheses pending measurements. IDF's stack parameter is bytes, unlike some upstream FreeRTOS ports. Compilation requires static allocation and time slicing. Idle priority allows sharing CPU with the idle task while higher-priority access work runs; this does not prove watchdog, scheduling latency or shared crypto-driver contention limits. No watchdog is disabled.

Boot creates only an empty blocked worker after the primitive check. It does not initialize an owner/session, submit a password, use randomness, open a listener, write flash or drive GPIO. The existing closed protected-owner probe remains separate. Initial ownership, native random service, TLS and live owner composition remain required.

## Sensitive handoff and failures

The owner first reserves an auth job, then transfers job/password to submit. Submit wipes both inputs on every path, including rejection. A rejected never-enqueued request permits the owner to ACK its unused auth reservation; a successful enqueue requires actual completion. The owner keeps only internal correlation IDs/generation and route/session state; the worker receives salt/cost, not the expected verifier or any authorization grant.

The worker runs the existing real skac_auth_work derivation outside access/HTTP callbacks, wipes its request and returns derived bytes, not an authentication boolean. Queue receives do not erase backing storage; this adapter explicitly clears consumed request/result item buffers under its exclusive one-item ownership invariant. That contract must not be broken by additional producers, peekers or direct queue access. This does not prove whole-process/stack/register zeroization or recovery from arbitrary memory corruption.

Take is nonblocking and clears its output on empty/error. Success transfers a sensitive result to the owner, which must call auth_finish with current monotonic time/generation or explicitly ACK a discarded actual completion and wipe it. A client that has disappeared does not prevent the owner draining/wiping completed work. No token is created by the worker. The owner must retain separate ownership of any pending password-change candidate and bind it to the initiating session; this adapter alone does not supply that workflow.

Startup failure is permanent for the boot. Unexpected receive/send failure reports a cross-task atomic fault and suspends the worker without retry; wrong completion IDs similarly close the adapter. No further request is accepted after a fault. The owning service must lock authentication/recover explicitly; no automatic respawn frees an uncertain job or reopens ownership. No error is silently converted into successful authentication. Arbitrary queue/memory corruption is beyond item cleanup guarantees.

## Evidence and remaining validation

Host tests compile the actual native worker source against a small independently authored pthread queue/task shim. They run actual PSA password derivations against a public synthetic fixture independently computed with Python hashlib, then feed the result through the real auth_finish/session core. Additional cases cover startup queue/task failure, blocked/uncollected single-slot occupancy, consumed caller/backing-buffer cleanup, timeout/revocation with an outstanding real KDF, mismatched IDs and closed queue faults. These are adapter/control-flow tests, not FreeRTOS emulation, entropy tests or physical execution evidence. Task/shim teardown exists only in tests; there is no production cancellation API.

Native ESP32/C3 compile/link and measured image/static memory evidence are recorded in IMPLEMENTATION_STATUS.md. Required before exposed service: owner event-loop/queue integration, native entropy and all PSA/TLS random consumers, session-bound candidate flow, task/stack high-water and heap budgets, actual 600000-iteration duration and watchdog behavior, crypto-lock contention during local access, abandoned-client draining and concurrent network overload. Hardware remains untouched.
