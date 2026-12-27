# Architecture decision records

Current authority: ADR-019 implements the maintainer scope correction and subsequent continuation authorization. ADR-033 is the current configuration-domain authority, superseding ADR-032 output ownership while retaining ADR-032 action/reconfiguration semantics and ADR-031 GPIO capability and active-ownership checks. ADR-040 governs the resource model; its 2026-12-05 closure records the residual issues. ADR-041 governs Phase B and the action engine contract. ADR-042 governs persistence compatibility until the first public release. ADR-043 governs installer delivery. ADR-044 limits when the setup AP opens. ADR-045 replaces per-credential rules with shared access profiles and adds per-keypad Default access. Prior ADR text below is preserved as historical reasoning/evidence; superseded status lines control applicability. Existing tests do not prove product completion.

## Index

| ADR | Title | Applies |
| --- | --- | --- |
| [ADR-001](#adr-001--native-local-appliance) | Native local appliance | In force |
| [ADR-002](#adr-002--initial-scope-and-independent-protocol) | Initial scope and independent protocol | In force |
| [ADR-003](#adr-003--hardware-configuration-and-build-identity) | Hardware configuration and build identity | In force |
| [ADR-004](#adr-004--default-deny-and-protocol-security-gate) | Default deny and protocol security gate | Partly superseded by ADR-019 (default deny remains) |
| [ADR-005](#adr-005--selective-infrastructure-reuse-and-licensing) | Selective infrastructure reuse and licensing | Partly superseded by ADR-019 (licensing boundaries remain) |
| [ADR-006](#adr-006--esp-idfnimble-candidate-baseline) | ESP-IDF/NimBLE candidate baseline | Historical; SDK choice superseded by ADR-009 |
| [ADR-007](#adr-007--bounded-asynchronous-side-channels) | Bounded asynchronous side channels | In force |
| [ADR-008](#adr-008--private-bootstrap-and-staged-publication) | Private bootstrap and staged publication | Historical; publication now needs maintainer authorization (AGENTS.md) |
| [ADR-009](#adr-009--autonomous-implementation-and-sdk-patch-baseline) | Autonomous implementation and SDK patch baseline | Partly superseded by ADR-019 (SDK v6.0.3 pin remains) |
| [ADR-010](#adr-010--explicit-configuration-authority-no-silent-fallback) | Explicit configuration authority, no silent fallback | In force |
| [ADR-011](#adr-011--pure-bounded-access-planning-and-internal-evidence-boundary) | Pure bounded access planning and internal evidence boundary | In force |
| [ADR-012](#adr-012--version-bound-local-execution-and-fault-latched-recovery) | Version-bound local execution and fault-latched recovery | Partly superseded by ADR-032 (fault and bounded execution remain) |
| [ADR-013](#adr-013--audited-bbb-ring-reuse-with-a-fixed-message-boundary) | Audited BBB ring reuse with a fixed-message boundary | In force |
| [ADR-014](#adr-014--pinned-psa-backend-and-fail-closed-startup-primitive-check) | Pinned PSA backend and fail-closed startup primitive check | In force (evidence retained) |
| [ADR-015](#adr-015--closed-ownersession-core-with-completion-owned-worker-reservations) | Closed owner/session core with completion-owned worker reservations | Deferred |
| [ADR-016](#adr-016--explicit-protected-owner-storage-without-automatic-provisioning) | Explicit protected owner storage without automatic provisioning | Deferred |
| [ADR-017](#adr-017--revoke-before-owner-persistence-and-reconcile-explicitly) | Revoke before owner persistence and reconcile explicitly | Deferred |
| [ADR-018](#adr-018--static-completion-owned-native-authentication-worker) | Static completion-owned native authentication worker | Deferred (PR #10 closed, branch kept) |
| [ADR-019](#adr-019--practical-v1-recovery-and-bbb-baseline) | Practical V1 recovery and BBB baseline | In force: current authority |
| [ADR-020](#adr-020--bbb-configuration-ap-and-authenticated-local-http-first) | BBB configuration AP and authenticated local HTTP first | Superseded by ADR-021 |
| [ADR-021](#adr-021--restore-optional-bbb-authentication-and-verify-credential-ux) | Restore optional BBB authentication and verify credential UX | In force |
| [ADR-022](#adr-022--bounded-native-touch-diagnostic-path) | Bounded native Touch diagnostic path | In force |
| [ADR-023](#adr-023--restore-bbb-ux-and-guided-named-device-setup) | Restore BBB UX and guided named-device setup | In force |
| [ADR-024](#adr-024--early-bounded-multi-keypad-support-and-independent-enhanced-ids) | Early bounded multi-keypad support and independent enhanced IDs | In force |
| [ADR-025](#adr-025--practical-v1-local-access-composition) | Practical V1 local access composition | In force; resource assumptions superseded by ADR-029, domains by ADR-033 |
| [ADR-026](#adr-026--device-scoped-appliance-ux-and-private-delivery) | Device-scoped appliance UX and private delivery | In force; resource assumptions superseded by ADR-029 |
| [ADR-027](#adr-027--local-keypad-removal-and-text-hardware-templates) | Local keypad removal and text hardware templates | In force |
| [ADR-028](#adr-028--board-pin-declarations-are-separate-from-output-wiring-and-actions) | Board pin declarations are separate from output wiring and actions | Partly superseded by ADR-031 |
| [ADR-029](#adr-029--bounded-appliance-quality-and-measured-c3-memory) | Bounded appliance quality and measured C3 memory | In force; history ring superseded by ADR-039 |
| [ADR-030](#adr-030--optional-hardware-roles-and-reviewed-nonsecret-restore) | Optional hardware roles and reviewed nonsecret restore | Partly superseded by ADR-031 (settings restore remains) |
| [ADR-031](#adr-031--template-owned-board-roles-and-actual-gpio-ownership) | Template-owned board roles and actual GPIO ownership | Partly superseded by ADR-032 (GPIO capability checks remain) |
| [ADR-032](#adr-032--template-owned-outputs-and-ordered-action-semantics) | Template-owned outputs and ordered action semantics | Partly superseded by ADR-033 (action semantics remain) |
| [ADR-033](#adr-033--four-configuration-domains) | Four configuration domains | In force: configuration domains; Profiles domain added by ADR-045 |
| [ADR-034](#adr-034--physical-credential-management-stays-in-the-switchbot-app) | Physical credential management stays in the SwitchBot app | In force |
| [ADR-035](#adr-035--retain-gpl-30-only-and-close-the-vendor-licensing-investigation) | Retain GPL-3.0-only and close the vendor licensing investigation | In force |
| [ADR-036](#adr-036--qualify-esp32-s3-separately-from-the-beta-installer) | Qualify ESP32-S3 separately from the beta installer | In force |
| [ADR-037](#adr-037--qualify-esp32-c6-separately-from-the-beta-installer) | Qualify ESP32-C6 separately from the beta installer | In force |
| [ADR-038](#adr-038--optional-http-request-actions) | Optional HTTP Request actions | In force |
| [ADR-039](#adr-039--flash-is-the-access-history-archive) | Flash is the access history archive | In force |
| [ADR-040](#adr-040--deterministic-resource-model-and-stabilization-before-phase-b) | Deterministic resource model and stabilization before Phase B | In force: resource model |
| [ADR-041](#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract) | Phase B: access schedules, conditional actions and action engine contract | In force: Phase B; rule record and credential schedule replaced by ADR-045 |
| [ADR-042](#adr-042--no-backward-compatibility-before-the-first-public-release) | No backward compatibility before the first public release | In force until the first public release |
| [ADR-043](#adr-043--the-web-installer-is-a-github-pages-site-built-from-each-release) | The web installer is a GitHub Pages site built from each release | In force: installer delivery |
| [ADR-044](#adr-044--the-setup-ap-opens-only-on-deliberate-request) | The setup AP opens only on deliberate request | In force: setup AP exposure, API Host check, secrets bound to their destination |
| [ADR-045](#adr-045--access-profiles-and-per-keypad-default-access) | Access profiles and per-keypad Default access | In force: credential-to-action model, Default access |
| [ADR-046](#adr-046--mqtt-payloads-match-the-http-body) | MQTT payloads match the HTTP body | In force |

## ADR-001 — Native local appliance

- **Status:** Accepted.
- **Context:** Access decisions must survive loss of every network service.
- **Alternatives:** ESPHome automation, Home Assistant authorization, native ESP-IDF with local policy.
- **Decision:** Native ESP-IDF, no ESPHome/Home Assistant dependency; ESP32 owns local credential resolution/rules/GPIO; MQTT optional, HA later.
- **Rationale:** Explicit ownership and bounded local behavior support appliance UX and outage resilience.
- **Evidence:** Maintainer accepted decisions and standalone acceptance criteria; BBB native components at the pin in history/REFERENCE_ANALYSIS.md.
- **Consequences:** Must own provisioning, web, storage, updates, testing and resource budgets; external outages cannot gate GPIO.

## ADR-002 — Initial scope and independent protocol

- **Status:** Accepted.
- **Context:** Protocol uncertainty and unlicensed research references require narrow scope and traceable facts.
- **Alternatives:** Fork/port reference, support all models initially, independent Touch-first implementation.
- **Decision:** Touch first; independently implement protocol using documented provenance; separate transport, interpretation/security and app dispatch.
- **Rationale:** Reduce unsupported claims and coupling while retaining transparent credit.
- **Evidence:** Master specification; A/A2 no detected explicit license at pinned trees.
- **Consequences:** No unlicensed code/tests/assets copied; branch/capture authority and authorized evidence are M3 gates; mandatory acknowledgement retained; not a clean-room claim.

## ADR-003 — Hardware configuration and build identity

- **Status:** Accepted direction; validation design proposed.
- **Context:** BBB profiles hard-code pins and board-named release artifacts.
- **Alternatives:** Compiled per-board firmware; unrestricted runtime GPIO; constrained runtime hardware manager.
- **Decision:** Binaries by SoC/memory/layout, runtime validated pins/templates; generic first boot with no arbitrary output. Initial validation proposals ESP32/C3.
- **Rationale:** Portability without sacrificing capability/reservation checks.
- **Evidence:** BBB board_config.c/Kconfig, boards.json and OTA generator at pinned commit.
- **Consequences:** Need SoC plus module reservation policy, safe recovery and physical boot measurements; software cannot infer all wiring.

## ADR-004 — Default deny and protocol security gate

- **Status:** Superseded in development gating by ADR-019. Default deny and correct available verification remain; intrinsic manufacturer limits do not block isolated interoperability development. Production risk decisions are separate.
- **Context:** CTR is unauthenticated; focused GCM branch uses 16-bit tag and same request/reply nonce.
- **Alternatives:** Decrypt-only acceptance, assume GCM security, require demonstrated compatible guarantees.
- **Decision:** Invalid/unknown/ambiguous/unauthenticated events cannot authorize outputs. No verification downgrade. Block production release without adequate demonstrated security.
- **Rationale:** Compatibility success cannot prove authenticity or replay resistance.
- **Evidence:** Static aes_ctr.cpp/gcm_session.cpp inspection and branch README security limits at GCM pin.
- **Consequences:** M3 may remain research-only; short-tag throttling/session checks cannot be described as full authentication.

## ADR-005 — Selective infrastructure reuse and licensing

- **Status:** Clarified/superseded in reuse priority by ADR-019. BBB is the practical infrastructure baseline; licensing/notices boundaries remain accepted.
- **Context:** BBB offers native appliance infrastructure but includes target coupling and different security defaults.
- **Alternatives:** Wholesale copy, rewrite every facility, selective audited adaptation.
- **Decision:** GPL-3.0-only for SKAC-authored material; selective BBB reuse with notices/provenance; no purported relicensing of unresolved third-party material.
- **Rationale:** Reuse proven concepts without reproducing board/security limitations or assuming rights.
- **Evidence:** BBB LICENSE/README and inventory; root LICENSE_POLICY.md.
- **Consequences:** File-level/transitive audit before imports; preserve version grants and authorship; no code imported in M0.

## ADR-006 — ESP-IDF/NimBLE candidate baseline

- **Status:** Phase 0 proposal; development SDK selection superseded by ADR-009, hardware/role evidence still open.
- **Context:** BBB lockfiles use IDF 6.0.0; loose manifests do not prove older-version support. Keypad server roles differ from BBB scanner.
- **Alternatives:** v6.0 at `662a3be354759d9487bf4b1a629fadb766cb1800`; v5.5 at `8c750b088c7cd857d079c0eeb495da199b359461`; automatic latest SDK.
- **Decision:** Recommend v6.0/NimBLE compatibility spike and reviewed current patch selection; v5.5 fallback only for a concrete blocker.
- **Rationale:** Minimize evidenced infrastructure porting cost; do not select merely by newest version.
- **Evidence:** BBB lockfiles/configs/README; versioned Espressif NimBLE docs linked in ARCHITECTURE.md.
- **Consequences:** Test ESP32/C3 role coexistence, memory, GPIO drivers and crypto API; no build/compatibility result claimed.

## ADR-007 — Bounded asynchronous side channels

- **Status:** Accepted independence requirement; detailed semantics proposed.
- **Context:** Logging, flash, web and broker activity can stall embedded access handling.
- **Alternatives:** Synchronous fan-out in BLE callback; independently bounded workers and one local output owner.
- **Decision:** Local ordered access/output path; bounded asynchronous MQTT/history/diagnostics, immutable config snapshots, explicit overflow outcomes.
- **Rationale:** Deterministic action ownership and measurable network-independent latency.
- **Evidence:** Standalone requirements and BBB direct BLE→GPIO/MQTT dependencies; proposed contracts.
- **Consequences:** Set capacities/deadlines from measurements; no promise of distributed exactly-once delivery or durable audit.

## ADR-008 — Private bootstrap and staged publication

- **Status:** Historical authorization; current workflow is ADR-019. Private/main and separate publication/production approval remain accepted.
- **Context:** New project has unresolved protocol rights/security and no firmware validation.
- **Alternatives:** Public launch/releases during bootstrap; private research and explicit later gates.
- **Decision:** Independent private repository/main; authorized documentation commit/push only. No releases, Pages deployment or production flashing without separate approval.
- **Rationale:** Match scope and avoid presenting planned functionality as a product.
- **Evidence:** Explicit maintainer Phase 0 authorization.
- **Consequences:** No publishing workflows in bootstrap; first implementation and M3 require scope/gate review.

## ADR-009 — Autonomous implementation and SDK patch baseline

- **Status:** Autonomous priorities superseded by ADR-019; SDK v6.0.3 pin retained. Latest maintainer continuation authorizes revised incremental implementation, not the obsolete roadmap.
- **Context:** After Phase 0 the maintainer explicitly requested a goal through project completion with open points retained for final review. SDK v6.0.3 is a bugfix patch in BBB's existing 6.0 family.
- **Alternatives:** Stop at Phase 0; use unpatched 6.0; move to a newer major/minor without dependency evidence; use the 6.0.3 patch.
- **Decision:** Proceed autonomously in small tested increments, private commits/pushes, with a consolidated final-review register. Pin SDK v6.0.3 commit `76f5dedd9950a3012fee8fb7d5586df21fc67802` and CI image digest in config/toolchain.json. Preserve all evidence/security/licensing gates and separate public-release/production authorization.
- **Rationale:** Avoid repeated routine approvals while retaining reviewable decisions; use family-compatible fixes, including the official HTTP request-length fix, before exposing networking.
- **Evidence:** Maintainer's follow-up instruction; [official 6.0.3 release](https://github.com/espressif/esp-idf/releases/tag/v6.0.3); exact checked-out commit and tool manifest. Build/test results live in history/IMPLEMENTATION_LOG.md.
- **Consequences:** Phase 0 authorization language is historical, not a bar to implementation. No hardware flashed. BLE roles/coexistence and final production SDK support remain evidence-dependent. SDK compiler tools are esp-15.2.0_20251204 for Xtensa/RISC-V; CI uses a digest-pinned official image and a source-SHA check.

## ADR-010 — Explicit configuration authority, no silent fallback

- **Status:** Implemented initial nonsecret hardware configuration persistence; physical power-cut validation pending.
- **Context:** Blindly loading the highest surviving valid snapshot can revive a revoked policy after damage to a newer configuration. NVS does not provide cross-key application transactions.
- **Alternatives:** Raw native-struct blob; dual-bank newest-valid fallback; versioned canonical encoding plus authoritative commit marker.
- **Decision:** Explicit little-endian versioned bounded wire format with CRC32 corruption detection; stage inactive bank, commit/read back, then atomically update a separate authoritative generation/bank marker. Load only the referenced generation. Corrupt/incompatible committed state enters recovery rather than reviving the old bank. A failed save requires reload because backend failure may have happened after commit.
- **Rationale:** Keep recoverability without silently rolling back authorization. Avoid padding/ABI dependency and partial in-memory application.
- **Evidence:** Independent config/store implementation and host fault-injection tests. ESP-IDF 6.0.3 docs/en/api-reference/storage/nvs_flash.rst describes power-loss behavior, including the new key-value pair caveat and unstable-power limitations.
- **Consequences:** Single configuration owner; backend must atomically replace and durably commit each individual key. No secrets in this format, CRC is not authenticity, no schema migration beyond rejecting unsupported versions yet. No physical NVS crash guarantee inferred from host fake storage. Hardware capability validation remains separate from structural config validation.

## ADR-011 — Pure bounded access planning and internal evidence boundary

- **Status:** Implemented policy foundation with synthetic evidence; no production protocol/output integration.
- **Context:** M3's physical authentication gate is unresolved, but the independent local registry/rule engine can be implemented/tested against synthetic inputs. Untrusted administration must never set a `valid=true` event or remap an old GPIO index after configuration changes.
- **Alternatives:** Protocol directly actuates; externally writable validation flag; pure planner with opaque internal evidence and version-bound plans.
- **Decision:** Fixed-memory single-owner policy core, scoped credential keys, explicit Lock selector, default-deny zero state, high-water ingress ordering, revision-checked policy copies and hardware-generation-bound plans. Sort rules by priority/ID, actions by index; reject overlapping GPIO commands across matching rules. Keep envelope construction private and reject limited-native assurance.
- **Rationale:** Test authorization independently without treating synthetic tests or native compatibility as cryptographic proof. A consumed denied event cannot become authorized after a policy edit. Configuration changes cannot silently retarget a future executor's stale plan.
- **Evidence:** Independent skac_access implementation and test_access host sanitizer tests; build results in history/IMPLEMENTATION_LOG.md. No wire constants or unlicensed fixtures imported.
- **Consequences:** No runtime verifier currently issues accepted envelopes. Opaque typing is not a cryptographic defense against compromised firmware. Registry/rules remain RAM-only, no learning/admin/output path yet. Future dispatcher/provider/config integration must validate associations, provider references and both generations; M3 acceptance still precedes real physical authorization.

## ADR-012 — Version-bound local execution and fault-latched recovery

- **Status:** Historical executor semantics; ADR-032 supersedes its output modes, pulse non-extension and same-output rejection details. Fault and bounded execution principles remain.
- **Context:** Physical effects must not depend on optional networking; pulse retriggers, stale plans and ambiguous driver failures need deterministic semantics. Per-rule cross-provider completion order is not meaningful with asynchronous MQTT.
- **Alternatives:** Synchronous mixed provider calls; one sleeping task per pulse; bounded single-owner GPIO-first execution with independent enqueue phase.
- **Decision:** Prevalidate a whole plan against boot/sequence/policy/hardware/modes before effects; execute GPIO in plan-relative order, then MQTT enqueues in plan-relative order. Ignore active pulse retriggers; drive expiry by monotonic ticks. On GPIO error disarm, latch uncertainty/fault, skip remaining GPIO and attempt inactive shutdown. Recovery ticks never auto-clear/re-arm. Require advancing policy revision and canonical hardware-generation consistency for reconfiguration.
- **Rationale:** Broker failure cannot delay local actuation; malformed late actions cannot partially admit. Driver errors cannot silently leave a trusted-active state or cause automatic retries. Physical effects already made are not reversible transactions.
- **Evidence:** Independent skac_executor implementation and fake-driver/fake-clock tests. No real GPIO, broker, timing or physical safety result is claimed.
- **Consequences:** Refines provisional mixed action ordering into two deterministic phases. Callbacks must be bounded/nonblocking and called only by the owner task. No native GPIO/MQTT adapter or runtime owner exists yet; admin authorization, watchdog/maintenance behavior and hardware measurements remain required. Generic execution is not an authentication boundary and must never be exposed as plan injection.

## ADR-013 — Audited BBB ring reuse with a fixed-message boundary

- **Status:** Implemented and wired to boot diagnostics; streaming/native timing not validated.
- **Context:** BBB's small GPL console ring is reusable, but global vprintf capture could export sensitive third-party/application output into a future web stream.
- **Alternatives:** Rewrite an equivalent ring unnecessarily; reuse the global log hook; adapt the licensed ring with explicit fixed-code input.
- **Decision:** Adapt the pinned BBB source/header with notices and retain bounded RAM/cursor logic. Remove global log interception and formatting; expose only reviewed constant-message codes and monotonic metadata. Bound reads to eight records per lock, upgrade sequence width and report lost/future cursor gaps.
- **Rationale:** Reuse the proven small infrastructure component while making sensitive arbitrary text impossible at this sink's public boundary. Keep diagnostics separate from authorization and access history.
- **Evidence:** BBB source/header/root README and LICENSE at bf5822b2f4822e2722da7d9a2818482e5dfdd87b; scoped audit in THIRD_PARTY_NOTICES.md/P-012; host/native results in history/IMPLEMENTATION_LOG.md.
- **Consequences:** Third-party attribution and modification record are mandatory. This is explicit licensed adaptation, not independent new ring code. Future SDK serial logging still needs a privacy audit; fixed codes do not prove system-wide redaction. SSE authentication, boot cursor binding and backpressure remain unimplemented. No confidential frame/credential string input is added.

## ADR-014 — Pinned PSA backend and fail-closed startup primitive check

- **Status:** Implemented evidence retained; optional helper/startup choices are not prerequisites to V1 AP/web. No new general RNG/security framework is required by ADR-019.
- **Context:** Administrative verification needs real cryptographic primitives; mock session tests cannot establish them. IDF v6.0.3 uses current PSA APIs and external native RNG conditions. A wrapper compiled but removed by the linker would not prove native API linkage.
- **Alternatives:** Substitute unrelated system crypto in host tests; mock all crypto; vendor a second library; build the pinned SDK submodule and use PSA consistently.
- **Decision:** Pin/fetch the exact external Mbed TLS/TF-PSA source, test actual SHA256/PBKDF2 with an explicit host symmetric configuration, and use the same wrapper APIs natively. Execute the lightweight public known-answer check during a documented startup entropy window before peripheral/radio use; fail closed on error and always close the window. Do not supply an unreviewed random-byte adapter or expose administration yet.
- **Rationale:** Separate actual primitive evidence from policy tests and hardware claims, avoid unnecessary crypto dependencies and prevent unsafe post-boot entropy assumptions. Keep library error cleanup and input bounds explicit.
- **Evidence:** Pinned SDK/submodule headers/source, host primitive results, RFC7914 section 11, source entropy ordering and native build/link results in history/IMPLEMENTATION_LOG.md.
- **Consequences:** Native/host feature configurations differ; host results do not prove ESP acceleration/entropy/timing. Primitive vector costs are not password policy. Host tests now need the pinned external source (verified cache/fetch or SDK path), with no vendored/generated source in Git. Native startup prerequisites must be preserved when adding ADC/I2S/radios. Protocol authenticity/replay and production gates are unchanged.

## ADR-015 — Closed owner/session core with completion-owned worker reservations

- **Status:** Deferred optional design under ADR-019; custom owner/session/KDF policy is not mandatory V1 administration. Historical code/tests retained.
- **Context:** Optional auth, unsalted verifiers, bearer-token exports and abandoned expensive login work violate secure appliance requirements. Page reload needs CSRF recovery without exposing stored configuration secrets or keeping an idle session alive.
- **Alternatives:** Reuse BBB's optional Basic/SHA256 model; perform KDF in the access task; free job slots on client timeout; bounded owner state plus isolated derivation and a synchronizer nonce.
- **Decision:** Closed default owner state; versioned salted PBKDF2 record with minimum 600000 iterations; strict bounded UTF-8 password objects; one salt-only worker reservation released only on completion/ack, not timeout/revoke; compare derived bytes against the current owner. Four RAM sessions retain bearer hashes and per-session CSRF nonce, with protected read recovery, no idle refresh from reads and short rights/generation-bound internal grants. Revoke on corruption/provider failure/clock anomalies; no automatic claim/reset.
- **Rationale:** Prevent aborted requests from amplifying KDF work and stale results/grants from surviving credential changes. Standard session-bound CSRF recovery supports reload without returning stored configuration/password/key data. Protect bearer tokens while preserving normal browser operation.
- **Evidence:** Actual 600000-iteration record/correct/wrong worker tests plus separate state fixtures; PSA KATs; OWASP session/CSRF guidance; full limits and evidence in history/AUTHENTICATION.md/IMPLEMENTATION_STATUS.md.
- **Consequences:** Worker timeout is initially 120 seconds, grant validity five seconds; values remain subject to native cost/priority/watchdog and UX review. No CSPRNG adapter, worker task, secret persistence or listener is wired at boot. Internal C grants are not signed external capabilities. TLS/origin/cookie/body/redaction and native entropy must be completed before exposing administration. BBB auth was not copied because its defaults/exports do not satisfy these accepted boundaries.

## ADR-016 — Explicit protected owner storage without automatic provisioning

- **Status:** Deferred optional protected-store design under ADR-019. Flash encryption/provisioned NVS keys are not V1 prerequisites; existing layout/history preserved.
- **Context:** Persisting an owner verifier in ordinary config or treating storage failure as a new-device claim breaks the closed administration model. SDK default initialization may create keys, and secure-open success alone does not prove a previously opened partition was encrypted.
- **Alternatives:** Plain NVS verifier; auto-enable security/eFuses; custom application cryptography; explicitly guarded SDK encrypted NVS with preprovisioned protected keys.
- **Decision:** Typed single-owner authoritative blob, canonical encoding/generation CAS, library readback comparison and no older-record fallback. Require protection before each IO stage. Native startup requires existing flash encryption/protected NVS keys, closes the exclusively owned partition before secure open and never generates keys/erases/programs fuses. Keep missing/corrupt/unprotected administration closed. Introduce incompatible development layout 4m-dev-v2 and isolate build caches by layout.
- **Rationale:** Use SDK protection without inventing crypto or silently provisioning irreversible hardware security. A single atomic blob needs no multi-key journal; CAS handles software revisions but cannot defeat physical rollback. Separate initial ownership and secure provisioning from low-level persistence.
- **Evidence:** Pinned SDK implementation paths, official encryption guide, host fault tests and native builds recorded in history/PROTECTED_STORAGE.md/IMPLEMENTATION_STATUS.md.
- **Consequences:** Unprovisioned generic devices remain unable to administer; initial browser/physical ownership and production security profiles remain unsolved. XTS/CRC do not provide authenticated storage or physical rollback resistance. No OTA migration from the previous development layout; only owner records have a protected schema. No native hardware claim follows from host fakes or compilation.

## ADR-017 — Revoke before owner persistence and reconcile explicitly

- **Status:** Deferred optional owner/session coordination under ADR-019; not a V1 implementation gate.
- **Context:** A write error can follow durable commit; leaving old sessions/verifiers usable or automatically retrying can contradict the stored owner. The short delayed grant is unsuitable for carrying authorization through an expensive KDF.
- **Alternatives:** Save then revoke; silently reload/retry after any error; revoke before IO with a fresh commit authorization and explicit recovery.
- **Decision:** One internal coordinator privately tracks the durable generation. Reload first revokes and keeps auth closed on any storage failure. Replace requires a valid trusted-worker record and freshly revalidated CHANGE grant; revoke/expire existing sessions/jobs before CAS save. Install the verified candidate only on success, otherwise stay locked until trusted explicit reload/reboot. Always wipe the transferred candidate. Do not reset rate windows or ACK live workers on recovery.
- **Rationale:** Prevent old credentials/grants and late worker results from surviving ambiguous updates. A fresh authorization after derivation avoids extending five-second grants to cover expensive crypto. Do not treat absence as a claim permission.
- **Evidence:** Independent coordinator, actual auth/store components and synthetic fault/session tests in test_owner_admin; results and limits in history/IMPLEMENTATION_LOG.md/AUTHENTICATION.md.
- **Consequences:** Successful password change signs out all sessions; storage failure may require recovery and re-login with whichever record actually committed. Trusted scheduling must bind staged records to their originating session; no public verifier/grant DTO is permitted. No native owner service or password endpoint is enabled, and physical rollback/power-cut behavior remains unproven.

## ADR-018 — Static completion-owned native authentication worker

- **Status:** Deferred/excluded from default V1 under ADR-019. PR #10 closed unmerged on 2026-12-12; branch `feat/native-auth-worker` kept. Reopen only for a concrete V1 need.
- **Context:** A synchronous KDF in an access or web callback can delay local decisions. Queue length alone does not bound abandoned work if running and uncollected requests free admission slots. FreeRTOS queues retain copied sensitive bytes after receive.
- **Alternatives:** Per-request task; KDF in HTTP/access task; unbounded worker queue; one static task with a slot spanning enqueue through result collection.
- **Decision:** A firmware-lifetime static idle-priority worker with one request/result item each, exclusive admin-owner admission, no cancellation/respawn, explicit caller/consumed-item wiping and nonblocking owner polling. Keep reservation through timeout/disconnect and let only actual completion release it. Unexpected queue failure or mismatched result closes the adapter. Boot starts an empty blocked worker after crypto checks, with no owner/session/listener/job.
- **Rationale:** Bound expensive work and secret copies independently of client lifetime while preserving current-generation verification in the owner. Use time slicing without disabling watchdogs; task priority is not a substitute for measured crypto contention.
- **Evidence:** Pinned SDK static-task/queue API/config source, actual native worker source with pthread shim/real PSA derivation tests, native builds and resource evidence in history/IMPLEMENTATION_LOG.md/AUTH_WORKER.md.
- **Consequences:** 8192-byte stack plus static controls/messages is an initial development budget. Native scheduling, stack/heap/watchdog and radio/crypto contention need hardware evidence. A single internal caller is required; the future HTTPS facade must enqueue owner operations rather than call worker/auth directly from concurrent handlers. Password-change staging/entropy/ownership/TLS remain open.

## ADR-019 — Practical V1 recovery and BBB baseline

- **Status:** Accepted explicit maintainer correction; replaces conflicting earlier scope/gating. Subsequent continuation supersedes the temporary stop-after-review instruction.
- **Context:** Advanced authentication/protected storage/worker design preceded any AP, web or Touch demonstration; BBB reuse was too limited. Manufacturer-controlled limits were being treated as broad development gates.
- **Alternatives:** Continue the security-first roadmap; discard all work; retain useful work and implement a small BBB-based end-to-end prototype first.
- **Decision:** KISS, extensive authorized BBB reuse/minimal adaptation; Wi-Fi/AP and embedded authenticated local HTTP first, then independent Touch interoperability/available GCM checks and diagnostic credential display, then existing learning/GPIO/rules/executor, MQTT, logs/history, OTA/installer and final validation. No mandatory HTTPS/certificates/trust installation/custom USB ownership/encrypted-store/eFuse provisioning. Ordinary NVS is allowed with documented physical risks. Hold PR #10; defer custom auth/owner/worker frameworks. Preserve hardware independence, licenses/acknowledgement and supported verification; no wire redesign or invalid-tag acceptance. Intrinsic protocol limitations do not block isolated development; production risk remains separate.
- **Rationale:** Demonstrate usable functionality and reuse existing investment without losing concrete safety/provenance requirements. Complexity needs an actual requirement or demonstrated problem.
- **Evidence:** Maintainer's Mandatory Architecture and Scope Correction and follow-up autonomous continuation authorization; current worktree/PR metadata and pinned BBB source inventory in history/V1_RECOVERY_PLAN.md. No new hardware results or firmware implementation claimed by this review.
- **Consequences:** Current requirements live in updated AGENTS/spec/architecture/roadmap/security/register; older advanced design pages are historical/deferred. Continue incremental tests/private commits/pushes/PRs after recovery, no routine approval requests. Missing hardware/rights/permissions/quota block dependent tasks only. No public release, visibility change, production deployment or unauthorized flashing. The obsolete goal was paused; do not resume obsolete priorities.

## ADR-020 — BBB configuration AP and authenticated local HTTP first

- **Status:** Mandatory-auth/STA gating superseded by ADR-021; those unrequested choices caused the maintainer-reported regression. Historical evidence: Implemented V1-A source; both builds/14 host cases pass, authorized C3 clean boot/AP/server start observed. Live browser/STA/recovery acceptance remains pending.
- **Context:** The corrected roadmap requires usable configuration before Touch integration, without per-device TLS/USB/encrypted-owner prerequisites. BBB already implements Wi-Fi/AP, settings and local Basic authentication but its AP lifecycle stops BLE and its web component includes unrelated board/button services.
- **Alternatives:** Import all BBB services/boards unchanged; rewrite Wi-Fi/auth/web; adapt the existing managers and a small route/UI subset.
- **Decision:** Reuse BBB wifi_manager/auth_manager and selected HTTP helpers/CSS with notices. Remove BLE/button/board coupling, start first-use AP without STA, require configured Basic auth, reject partial stored auth and never auto-erase. Keep ordinary NVS; redact password/verifier exports, bound JSON/HTTP and check write origin/content type. Main no longer calls advanced auth/owner/worker gates. Retain the existing SDK/layout; pin only required cJSON. Shared factory AP default remains an explicitly documented isolated-lab bootstrap choice; editing it in the UI is still pending.
- **Rationale:** Deliver the first actual AP/web runtime with direct infrastructure reuse, minimal new routes and no replacement security platform. HTTP/trusted-network and physical-storage risks stay explicit rather than being claimed solved.
- **Evidence:** Exact BBB paths/license audit in THIRD_PARTY_NOTICES.md/P-019, immutable cJSON registry/files, actual builds/tests and authorized SuperMini installation/boot record in history/IMPLEMENTATION_LOG.md. Main-based branch excludes PR #10. No Mac network changes or eFuse programming.
- **Consequences:** The prototype exposes setup/status/Wi-Fi only, leaves relays unassigned and has no Touch handling yet. Hardware browser/STA/provisioning/recovery tests and missing Touch identity/reference input remain immediate work; production release/compatibility is not implied.

## ADR-021 — Restore optional BBB authentication and verify credential UX

- **Status:** Explicit maintainer correction implemented; real SuperMini HTTP/login/two-reboot and isolated browser UX checks passed.
- **Context:** The first AP/web prototype forced account creation, omitted password confirmation/show controls and left the maintainer unable to log in. These were unrequested changes to BBB behavior and inadequate validation, not accepted V1 requirements.
- **Alternatives:** Keep forced account/STA gating; remove authentication entirely; restore BBB's optional/default-off auth with complete settings UX.
- **Decision:** Configuration/Wi-Fi work without an account by default. Users may enable or disable HTTP Basic authentication. When enabling/changing a password, show two fields and a reveal toggle; reject mismatches in UI and firmware before persistence. Allow retaining an existing password through empty unchanged fields. Check actual login and enabled/disabled persistence across real device reboots; never ask for or log the maintainer's password. No TLS/custom owner/KDF-worker requirement.
- **Rationale:** Preserve BBB semantics and avoid preventable lockouts. A compiled/mock-tested flow is insufficient evidence for credential persistence and real browser/native decoding.
- **Evidence:** Maintainer feedback and actual on-device regression records in history/IMPLEMENTATION_LOG.md. Tests use public synthetic credentials only; genuine failures remain failures until corrected.
- **Consequences:** Prior mandatory-auth/first-use STA restrictions are superseded, not silently retained. HTTP with auth off permits LAN/AP peers to administer the device, requiring trusted-network deployment. The connected lab board is explicitly authorized for wipe/reinstall without backup; the Mac network must not change.


## ADR-022 — Bounded native Touch diagnostic path

- **Status:** Accepted implementation direction under maintainer KISS/interoperability scope; physical compatibility provisional.
- **Context:** AP/web foundation works; first useful prototype needs Touch event display, not additional administration infrastructure. The provisional focused GCM reference has no detected software license.
- **Alternatives:** Copy/port reference code (excluded by rights); redesign the wire protocol (excluded by scope); omit supported tag verification (excluded); independently implement facts with existing SDK primitives (selected).
- **Decision:** One bounded C protocol context per connection, native NimBLE service/active discovery, normalized diagnostic method/raw reference only, no physical action provider. Keep a 15-second session deadline, eight-poll budget, exact last-request dedup and bounded twelve-event RAM history. These limits are SKAC choices pending hardware observations. Use the exact pinned library's narrow private GCM API to calculate/verify the manufacturer's two-byte prefix; never expose unverified plaintext. BLE-only interface address override preserves Wi-Fi identity.
- **Rationale:** BBB BLE handles different devices; this protocol component must be new independent code. Actual BBB AP/web/auth remain reused. Native short-tag limitation is documented, not a demand to redesign the keypad or a blanket development blocker.
- **Evidence:** P-020 and PROTOCOL_RESEARCH.md pinned fact list; real external GCM known-answer self-tests plus independently authored synthetic negative/session cases. Physical pairing/events not yet observed.
- **Consequences:** No claim of strong AEAD/freshness or production authorization. Current access planner assurance remains unchanged until explicit local-action integration. SDK upgrades must revalidate the localized private API. No extra classes, ownership bootstrap, mandatory TLS or general protocol framework.
- **Amendment (2026-12-11, field evidence):** A connection carries any number of following credentials. A new opening after an action is answered with the running counter nonce, which the keypad keeps using; the 15-second deadline restarts at each verified action; the eight-poll budget applies per action. Evidence: [following credentials](evidence/TOUCH_FOLLOWING_CREDENTIALS.md).


## ADR-023 — Restore BBB UX and guided named-device setup

- **Status:** Accepted maintainer correction; implemented, physical cloud/Touch validation pending.
- **Context:** The flat form page omitted BBB network discovery and organization. Touch setup exposed address selection/credentials together rather than the reference's guided account workflow. This was not an authorized V1 descope.
- **Alternatives:** Keep the reduced page (rejected); design another UI/framework (unnecessary); reuse BBB navigation/settings/search and independently implement the reference workflow (selected).
- **Decision:** Reuse BBB header/status/nav/cards/themes/network scan/select/AP settings. Keep optional/default-off administration in System. Touch uses account connection → named account devices matched to live BLE → selection with name/model-family/MAC → real job progress → credential test. MAC remains visible secondary information, never a required manual setup field. No accepted feature is removed from V1.
- **Rationale:** Restores expected product behavior using existing investment. The unlicensed fork supplies workflow/protocol facts, not reusable UI code. A short-lived ESP-only cloud token avoids retaining or re-entering the account password between wizard steps; no local ownership/session framework is added.
- **Evidence:** P-022; host cloud-list/schema/limit and HTTP scan/error/auth tests; isolated exact-HTML browser checks; native C3 Wi-Fi scan PASS (10 networks, names not logged). Actual account/Touch pairing remains unverified.
- **Consequences:** Account RAM/token/list and worker/HTTP resource bounds are explicit. Future UI changes must preserve baseline interactions and remaining V1 scope; do not substitute a plain CSS-styled form page or silently drop settings. No public release or production action permission.


ADR-023 maintainer amendment: remove the redundant physical-model/ownership checkbox. Only account-matched nearby candidates are offered, and firmware rechecks account membership/session/nearby state before association. The pair API takes only the selected device ID. Earlier confirmation-checkbox browser evidence remains historical, not a current UX requirement; names/model-family/MAC remain visible and protocol verification unchanged.

## ADR-024 — Early bounded multi-keypad support and independent enhanced IDs

- **Status:** Accepted maintainer direction; software implementation under validation; physical multi-keypad behavior pending.
- **Context:** Inside/outside keypads or two gates need source-scoped credentials before local rules become mature. Enhanced fingerprint enrollment can emit separate sensor IDs for one finger.
- **Alternatives:** Defer multi-keypad until after rules; duplicate a full controller/policy per keypad; mandatory person grouping/cloud metadata; a bounded per-peer registry and one shared policy.
- **Decision:** Four association records, three concurrent NimBLE links, separate peer security/session state and pairing generation, source-labelled events, one shared local policy. Lock rules have explicit source/generation. Keep enhanced IDs distinct and allow manual assignment to the same action; show that warning. No extra cloud integration or mandatory identity grouping.
- **Rationale:** Prevent singleton assumptions and ID collisions now with small fixed tables, while retaining existing policy/executor and device wire protocol.
- **Evidence:** Pinned IDF v6.0.3 NimBLE Kconfig permits multiple connections on ESP32/C3; ESP32 controller default three links, C3 default six BLE activities. Existing credential keys already carry device/generation. Enhanced-slot sources: P-026. Actual two-device behavior is not inferred from SDK settings.
- **Consequences:** Private NVS table with legacy load, per-device generation invalidation, bounded memory and controller-global event ordering. Synthetic isolation/negative tests and both target builds required; a second authorized Touch is needed for physical acceptance. Current GPIO/MQTT integration remains pending. Supersedes the singleton diagnostic composition limit in ADR-022, not its protocol/provenance checks.

## ADR-025 — Practical V1 local access composition

ADR-029 supersedes the resource, storage and history assumptions below. ADR-033 defines the current split between the board template and installation outputs. Native assurance, product scope and device isolation remain in force.

- **Status:** Accepted corrected maintainer scope; implemented in the development prototype, physical access validation pending.
- **Context:** Diagnostic events alone do not deliver the accepted credential/name/multiple-action/GPIO/MQTT workflow. Existing strict policy admission rejects limited manufacturer-native verification.
- **Alternatives:** Retain diagnostic-only behavior; falsely label native data AUTHENTICATED_FRESH; rebuild the rule/executor infrastructure; explicitly compose the existing registry/planner/executor with correctly verified native events.
- **Decision:** Use the existing bounded core and executor with one shared policy, runtime hardware validation and a separate MQTT enqueue task. The internal native admission entry point accepts LIMITED_NATIVE after the actual supported GCM checks; the public strict entry point continues rejecting it. No cryptographic check or failed-tag behavior changes, and no claim of protocol replay protection is added. Unknown/disabled/stale/unconfigured credentials have no physical actions. Ingress configuration revision prevents queued pre-edit events authorizing under a later policy.
- **Rationale:** Implements the device's actual protocol and local-first product without redesigning manufacturer-controlled limitations or duplicating the application engine. Local lookup/action work does not call cloud, broker, web or NVS.
- **Evidence:** Existing pinned protocol research and maintainer scope correction; real GCM tests; settings/policy/executor negative and roundtrip tests; native API smoke tests. Physical relay timing, outage matrix and multiple Touch behavior remain separate evidence gates.
- **Consequences:** Preserve the limited native assurance label and deployment risks. Explicit user configuration can activate isolated outputs; this is not production authorization. Configuration persists as one versioned target-bound JSON blob in the existing config NVS partition, unifying hardware generation with actions/rules. Existing skac_config validation, hardware checks and executor remain reused; the earlier hardware-only store is retained/tested but not a second live source. Wi-Fi/auth/MQTT and pair keys retain their existing separate stores. No per-access flash writes. Failed allocation/validation/save cannot activate a candidate. Rewiring/template imports disable affected credential assignments for review. Advanced owner/HTTPS/eFuse requirements remain deferred.

## ADR-026 — Device-scoped appliance UX and private delivery

Resource/storage/history assumptions below are superseded by ADR-029; native assurance, product scope and device isolation remain in force.

- **Status:** Accepted maintainer UX and delivery requirements; implementation and validation recorded in history/IMPLEMENTATION_LOG.md.
- **Context:** A singleton status beside multiple devices, inline hardware association and a generic Activity disclaimer obscure the user's task.
- **Alternatives:** More flat forms; a framework rewrite; preserve BBB infrastructure while organizing routes by task and device.
- **Decision:** Self-contained keypad cards, individual device credential/action/history pages, stable editing with eight-second live detection, enhanced warning beside fingerprint/action assignment, and a separate account/selection/progress/test page with explicit busy login. Shared output/action/MQTT settings remain controller-wide. Add BBB-based redacted SSE diagnostics and manual OTA; package precompiled images by SoC/layout for the browser installer, never board pins. Templates are runtime output configuration data.
- **Rationale:** Makes the controller usable with multiple keypads, reuses application infrastructure and avoids claiming unimplemented device credential enumeration.
- **Evidence:** UX_FLOWS.md, pinned BBB source inventory, isolated browser checks and actual native API/build evidence. ESP Web Tools official manifest documentation confirms automatic chip selection; the actual USB browser flash path still requires isolated hardware validation.
- **Consequences:** Plain local HTTP/optional auth remain. OTA checks project/chip/layout and SDK image integrity, safely pauses outputs and preserves NVS; integrity is not publisher authentication. The existing rollback-enabled bootloader now receives confirmation after healthy local service startup. The repeated-update test exposed the missing confirmation path; after correcting it, basic pending-image fallback and confirmed 0→1→0 updates are verified. Power-cut/migration coverage remains pending. Installer artifacts are generated privately and require >=4MB, reviewed headers and a secure browser context; no release/Pages/public distribution occurs. S3/C6/additional chips remain future validation targets. Preserve historical tests and supersede the generic Activity warning placement.

## ADR-027 — Local keypad removal and text hardware templates

- **Status:** Accepted maintainer UX correction; implemented in the prototype.
- **Context:** The prototype omitted controller-local keypad removal and used file import/export for hardware templates, where the requested interaction was editable text.
- **Alternatives:** Global reset (unrelated data loss), physical/account credential deletion (different operation), or file-only templates (rejected interaction).
- **Decision:** Add Remove keypad on the individual page; revoke its credential/Lock rules before deleting the private association, clear its RAM history, stop active relay outputs and preserve shared configuration. Templates are versioned SKAC JSON text with load-current/copy/apply, validated by the existing backend. No Tasmota schema claim.
- **Rationale:** Complete ordinary device lifecycle and let users paste/edit templates without file handling; reuse existing validators/stores instead of adding another configuration framework.
- **Evidence:** Source-scoped purge/restore rejection, authoritative empty table and HTTP auth/origin/input failure tests; synthetic browser invalid-text/conflict/draft/removal/mobile checks. Native compile/OTA evidence is recorded in history/IMPLEMENTATION_LOG.md.
- **Consequences:** Two stores are ordered for conservative failure: mappings can already be revoked when association-key removal fails, and UI reports retry. Persist a global generation high-water mark even with zero associations; reject pre-edit queued events before binding. Physical credentials/account membership are untouched. Logical NVS deletion is not physical sanitization. Physical remove/reassociate and interrupted-write campaigns remain unvalidated.

## ADR-028 — Board pin declarations are separate from output wiring and actions

The board-versus-action separation remains accepted. Its restriction to exposure/reservations only is superseded by ADR-031, which adds optional LED/button roles to this same template and replaces the static GPIO exclusion policy.

- **Status:** Historical board/output separation; ADR-032 supersedes its restriction of templates to exposure/reservations and its separate output editor. Unlink/text editing, named action references and per-SoC builds remain.
- **Context:** Builds were correctly per SoC/layout, but the facade treated chosen relay pins as proof of board exposure and called relay configuration a hardware template. This omitted the runtime board layer.
- **Alternatives:** Compiled board profiles (rejected), implicit exposure from relay pin requests (incorrect), or runtime board data separate from logical outputs/actions.
- **Decision:** Schema-2 board JSON contains name, target, exposed `gpio` and `reserved_gpio` only. Hardware owns the board and output wiring; Actions references named logical outputs. Firmware uses the board/chip capability intersection, validates pins on the backend, and rejects templates with output/action/timing fields. No per-board build flag or source branch.
- **Rationale:** A board describes wiring/capabilities; an action expresses behavior. Reuse the existing SoC validator and access/executor services without building another automation engine.
- **Evidence:** Source audit finds only esp32/esp32c3 targets and SDK-derived masks, no SuperMini profile. Focused tests cover unconfigured-board denial, two same-chip profiles, duplicate/undeclared/reserved pins, retained output/action settings, schema-1 migration and roundtrips. Browser checks cover Hardware/Actions separation and pin filtering. Native evidence is in history/IMPLEMENTATION_LOG.md.
- **Consequences:** Generic first boot offers no relay GPIO until configured. A template cannot exclude an already assigned pin; retain/review wiring explicitly rather than silently rewire. Successful board changes stop outputs and disable GPIO assignments for review. Legacy schema 1 preserves only already assigned GPIO in a minimal runtime profile, without guessing a complete board. Optional LED/button roles and a verified board catalog remain pending. No firmware format compatibility with Tasmota is claimed.


## ADR-029 — Bounded appliance quality and measured C3 memory

Status: Implemented resource correction, 2026-11-28; its RAM-resident history ring and ten-second batching are superseded by ADR-039. Supersedes conflicting resource, RAM-history and JSON-storage assumptions in ADR-025/026 and earlier provisional contracts. Accepted standalone behavior, BBB reuse, optional auth, per-device isolation and board-template authority remain unchanged. Larger C3 capacity remains explicit acceptance work, not a hidden promise.

Context: a nominal 128-credential registry with only 32 rules could not assign every credential. Raising every execution buffer with stored rule count would overflow small task stacks. Fixed-profile copies/full cJSON trees also consumed C3 contiguous heap needed by editing/setup. The response is bounded reuse of the existing policy/executor and native services, without another framework or deferred owner/auth subsystem.

Decision: ESP32-C3 has 64 saved credential slots plus four source-scoped Lock assignments (68 rules); ESP32/default host has 128 plus four (132). Both retain 32 shared actions, four actions per assignment, eight outputs and four associations/three BLE links. The core plan stays at 128 actions with per-selector validation. Live observations are a separate 32-entry oldest-eviction cache. UI reports target capacity; further increases need measured native memory/load evidence.

Configuration reads stream from one stable settings copy outside the execution mutex. Primary nonsecret backup/restore streams a 24-KiB compact profile with chip/generation/revision/pin checks and validation-only support. Native NVS uses two 2048-byte-chunk banks, staged readback and an authoritative CRC manifest. Legacy startup is read-only; edits wait for healthy firmware confirmation, so automatic fallback can still read the legacy settings. Later explicit save performs migration. C3 legacy JSON request parsing is limited to 8 KiB (ESP32 40 KiB). Ordinary exports omit stored secrets and never clone account/pairing state.

History has selected-size RAM, default 32/resource-gated 64/128 retention, zero-wait ingress and ten-second NVS batching. Eight-record pages bound JSON peaks. Immutable records preserve normalized source/reference, labels, up to four action IDs/outcomes and explicit time validity. V2 248-byte slots read old v1 232-byte slots without inventing old IDs/outcomes. History/storage failures do not become access authorization or block the local executor.

Ingress and optional MQTT use original monotonic age/revision checks with a two-second admission/submission budget. MQTT is online-only, non-retained QoS 0; busy/expired/offline work drops and delivery remains unconfirmed. Output/action disable/delete and source revoke are explicit; disabled-output filtering preserves unrelated enabled actions. Credential-reference reuse within one pairing requires administrator revoke/revalidation, without new cloud metadata. OTA reserves its waiting reboot task before staging, deletes it on failures and notifies only on accepted update.

Evidence: actual C3 baseline free/largest/minimum heap 53128/43008/31832 bytes; settings/core/plan/executor types 17368/9992/2096/560. Temporary unassigned action persistence/delete and normal OTA to ota_0 VALID retain Wi-Fi/auth/pairing and the existing GPIO10 output without activating access outputs. No credential/rule authorizations or access executions were configured by the test. Synthetic stream/codec/view/history/OTA-fault tests are separate from actual radio/relay proof. Populated runtime capacity, relay/MQTT/outages, second-device behavior, power cuts and flash wear remain open in OPEN_QUESTIONS.md.

ADR-029 integration follow-through: the native facade additionally validates representable credential/Lock rule IDs and MQTT action-table references, and JSON/compact restore both retain the exact pairing set. Activation failures latch a visible disarmed fault before profile promotion. Post-OTA testing exposed an 18112-byte editor frame on an 8192-byte service stack; the restore-only scratch profile is now heap-owned, the measured C3 editor frame is 752 bytes, and native editor/codec frames above 2048 bytes fail compilation. Focused source extraction, final 47-case host suite, both builds and actual C3 OTA/disabled CRUD evidence are in history/IMPLEMENTATION_LOG.md; these are not electrical or full-load proofs.

## ADR-030 — Optional hardware roles and reviewed nonsecret restore

- **Status:** Historical implemented increment. ADR-031 supersedes the separate LED/button setup UI/live operation and inherited static GPIO exclusions; the reviewed settings-restoration contract and bounded runtime services remain relevant. Earlier evidence below does not validate ADR-031.
- **Context:** The model already stored LED/button pins, but the product lacked their runtime UI/driver. Device backup restored access only, leaving other settings as references.
- **Alternatives:** Board-specific firmware, a new hardware task, secret-bearing device clones or a multi-store transaction framework would add unnecessary coupling/risk.
- **Decision:** Reuse chip/board validation, the existing local worker and SDK event task. Optional roles default to unused; recovery is a three-second AP request without reset/login bypass. Device file schema 2 offers explicit per-section review/save in existing BBB-derived forms, with excluded-password re-entry; access stays compact/validated and Touch keys are never imported. Complete disabled MQTT settings can be saved without connecting.
- **Rationale:** Close practical lifecycles while retaining known services and predictable local processing; no network call is introduced into the decision worker.
- **Evidence:** Focused synthetic driver/GPIO/event/MQTT and browser draft/password tests, pinned ESP32/C3 builds and C3 OTA/configuration evidence are recorded in history/IMPLEMENTATION_LOG.md.
- **Consequences:** No new native task or external dependency, no board variants/strap override or global NVS reset. Per-section saves are independent and can disconnect the browser; a complete secret/association migration and physical electrical proof are not claimed.

## ADR-031 — Template-owned board roles and actual GPIO ownership

- **Status:** Historical role/capability correction. ADR-032 supersedes its schema-2 role-only template and separate physical-output ownership. Its SDK capability, actual memory and active peripheral/console ownership rules remain current.
- **Context:** Separate role controls fragmented board setup, while a second hardcoded GPIO exclusion list contradicted template authority and prevented legitimate SuperMini pins/roles from being used.
- **Decision:** Editable schema-2 board JSON owns exposed `gpio`, `reserved_gpio` and optional `led:{gpio,active_low}` / `button:{gpio,active_low}`. Null/omission means unassigned. Remove the separate role editor and live `op:peripherals`. Keep logical outputs/actions separate, preserve compatible stored settings explicitly and never auto-enable a catalog template/new roles on an existing controller.
- **Validation boundary:** The SDK checks real input/output capability, actual flash/PSRAM use and active driver/console ownership (including `esp_gpio_is_reserved`), plus assignment conflicts. No second board blacklist or blanket strap/pad-JTAG/UART ban. Unavailable declared selector pins show reasons. Physical wiring and boot levels remain the maintainer's declared/validated board constraints.
- **C3 console/template:** Use native USB console for the C3 target, protecting GPIO18/19 and freeing UART20/21 when otherwise unowned. The supplied SuperMini template exposes GPIO0–10/20/21, has no extra board reservations and assigns LED8/button9 active-low: eleven expected relay choices. ROM/older bootloader pad activity remains an electrical limitation; no board binary or automatic bootloader rewrite follows.
- **Evidence and limits:** This records the correction, not new test/build/hardware results. Historical static-policy/separate-UI evidence remains superseded. Focused validation, both builds and any separately authorized device update must be recorded in history/IMPLEMENTATION_LOG.md; the documentation edit performs none of those operations.

## ADR-032 — Template-owned outputs and ordered action semantics

- **Status:** Partially superseded by ADR-033: outputs are installation configuration, not template content, and have their own editor and `delete_output` operation. Action semantics, reconfiguration matching, Manual Test/status and migration of legacy durations remain current.
- **Context:** Separate hardware output forms duplicated board configuration, output-level pulse modes conflicted with action behavior, and unrelated edits could reset live output state.
- **Decision:** Editable schema-3 board JSON is the sole physical authority: board name/target, exposed and reserved GPIO, optional LED/button roles, and named outputs `{name,gpio,active_low,enabled}`. Hardware is template editing plus read-only live commanded status; no parallel output/role form or `delete_output` operation exists. Actions refer to named outputs and own ON/OFF/TOGGLE/PULSE (per-action duration 1–60000 ms) or MQTT behavior. Ordered commands may target one output. PULSE sets ON and restarts the deadline; ON/OFF/TOGGLE cancel an older deadline even when the level is unchanged. The last command wins.
- **Reconfiguration:** Validate before effects. Match outputs by exact name first, then unmatched rename by unchanged GPIO. Preserve state/deadline only when matched GPIO, polarity and enabled status are unchanged. Drive changed/removed enabled outputs inactive through the old map before switching; initialize changed/new enabled outputs inactive through the new map. Preserve unaffected output states/deadlines and event high-water marks. Provider failure latches fault/disarms and attempts conservative inactive recovery with the currently valid map.
- **Manual Test/status:** `POST /api/actions/test` accepts a saved action ID, current configuration revision and explicit confirmation, then uses the normal executor guards. Draft actions are never run; history origin is `manual_test`. HTTP/SSE status samples executor state, including application boot ID/sample uptime, commanded HIGH/LOW, pulse remaining, disabled and fault state. It is not physical relay feedback. Development and automated tests never actuate real access hardware.
- **Migration:** Legacy profile JSON schemas 1/2 and SKAP v1 output definitions migrate to the board template; old pulse durations move to corresponding actions. New backups use SKAP v2, hardware configuration uses SKCF v2, and history writes SKAH v3 while reading v1/v2. Preserve compatible assignments and pairing; never guess relay pins or auto-enable a template on an existing controller. The generic SuperMini template has `outputs:[]`.
- **Validation boundary:** ADR-031's SDK GPIO capability, real flash/PSRAM and active peripheral/console ownership checks remain. No second board blacklist or blanket strap/JTAG/UART exclusions. This record adds no test, build or hardware evidence.

## ADR-033 — Four configuration domains

- **Status:** Accepted and implemented in the prototype. Supersedes ADR-032 output ownership and retains its action and reconfiguration semantics and ADR-031 capability and ownership checks. See the [roadmap](ROADMAP.md) and [implementation status](IMPLEMENTATION_STATUS.md).
- **Context:** ADR-032 embedded user-wired outputs in the board template, so one physical board model produced different templates depending on what each installation connected, and output editing was only possible through JSON.
- **Decision:** Board template = how the board is built. Outputs = what is connected to it. Actions = what those outputs do. Keypads = who can trigger those actions.
  - *Board template* (schema 4): `name`, `target`, exposed `gpio`, `reserved_gpio`, optional integrated `led`/`button` with polarity (and board-integrated peripherals when applicable). No outputs, relays, wiring, actions, durations, credentials or rules. Edited only as JSON in System → Hardware. Templates containing outputs are rejected with guidance; schema 2/3 templates without outputs remain accepted.
  - *Outputs*: installation configuration `{name,gpio,active_low,enabled}` (maximum eight), created, edited, disabled and deleted on the Outputs page through `output`/`delete_output`. GPIO must be exposed by the template, capable on the SoC and unassigned; no extra blacklist. No mode or pulse duration. Deleting an output referenced by an action is rejected naming the action; removing the template is rejected while outputs exist.
  - *Actions*: unchanged ADR-032 semantics (ON/OFF/TOGGLE/PULSE 1–60000 ms, MQTT). ON/OFF are logical; the executor applies output polarity.
  - *Keypads*: unchanged association, credential discovery/naming/authorization and multi-keypad isolation.
- **UI:** Main navigation is Keypads, Outputs, Actions, History, System. System contains Hardware, Wi-Fi and Access Point, MQTT, Authentication, Backup and Restore, Firmware and OTA, and Diagnostics sections; old `#wifi`, `#mqtt` and `#hardware` links redirect there. Outputs shows name, GPIO, polarity, logical ON/OFF and commanded HIGH/LOW via SSE. Actions shows each saved action with in-row Test (inline two-step confirmation), Edit and Delete; manual runs keep history origin `manual_test`.
- **Migration:** Binary SKAP v2 storage already keeps outputs apart from board metadata, so no NVS migration or erase is required. Exports use access schema 4 with top-level `outputs`; schema 1–3 restores keep existing outputs, actions, durations and mappings.
- **Evidence and limits:** The original decision was covered by host tests and a synthetic browser fixture. Later bench checkpoints verify compatible OTA and configuration retention. Electrical behavior and isolated output acceptance remain separate in the [implementation status](IMPLEMENTATION_STATUS.md).

## ADR-034 — Physical credential management stays in the SwitchBot app

- **Context:** The optional maintenance investigation evaluated whether a paired controller could read NFC occupancy with its existing shared key.
- **Alternatives:** Add a native maintenance workflow or keep credential enrollment, inspection and removal in the SwitchBot app.
- **Decision:** NO-GO for physical credential management in the current SKAC scope. The SwitchBot app remains responsible for credentials stored on the keypad.
- **Rationale:** The hardware experiment produced no verified occupancy response. Local access and automation already operate on credential references.
- **Evidence:** The bench stopped before the first occupancy request. Read feasibility and the need for a separate key remain inconclusive. See [the hardware findings](history/KEYPAD_MAINTENANCE.md).
- **Consequences:** Remove the unused codec and its synthetic tests from the active branch. SKAC retains pairing, local mappings and existing GCM verification. Preserve the experimental branch as research history.
- **Status:** Accepted maintainer decision.

## ADR-035 — Retain GPL-3.0-only and close the vendor licensing investigation

- **Status:** Accepted maintainer decision. The investigation is closed.
- **Context:** The review of the pinned ESP-IDF binary libraries for candidate `7bc077c` verified the radio redistribution grants and recorded unresolved questions about the Xtensa flash archive, applicable notices and GPLv3 Corresponding Source.
- **Alternatives:** Continue investigating vendor terms or pursue a GPLv3 §7 linking exception. Defer the remaining questions to distribution review while continuing development.
- **Decision:** Retain GPL-3.0-only for SKAC. The maintainer confirms ownership of SKAC and BBB. Preserve verified third-party licenses, notices and attribution. Adopt no linking exception and leave vendor outreach out of scope.
- **Rationale:** The recorded evidence is sufficient for the practical development scope. Further speculative research is unwarranted at this stage.
- **Evidence:** See the [firmware notice inventory](FIRMWARE_NOTICES.md) and the [historical review at `bca0220`](https://github.com/robertoamd90/switchbot-keypad-access-control/blob/bca0220c8fb3dde9276b79082eb1445fdbdd5dc4/docs/DISTRIBUTION.md).
- **Consequences:** Development and private validation continue. The remaining vendor questions are deferred to [distribution review](DISTRIBUTION.md#licensing-review-status). This decision leaves legal compliance unresolved and confers no distribution approval. Reopen the investigation only on concrete new evidence or explicit maintainer request.

## ADR-036 — Qualify ESP32-S3 separately from the beta installer

- **Status:** Accepted for build qualification. Hardware acceptance is pending.
- **Context:** The S3 can build the shared runtime configuration and partition layout with the pinned SDK. The first beta candidate already uses ESP32 and ESP32-C3.
- **Decision:** Add ESP32-S3 as a separate build and image-verification target on `4m-dev-v2`. Preserve runtime board templates and use actual SoC capability and ownership checks. Keep the two-target beta manifest.
- **Rationale:** The S3 application fits either OTA slot. Separate verification establishes build compatibility ahead of physical acceptance.
- **Evidence:** [SDK settings, linker report and image checks](evidence/ESP32_S3_QUALIFICATION.md).
- **Consequences:** Physical boot, radio, GPIO, OTA and resource headroom remain acceptance work before S3 installer inclusion.

## ADR-037 — Qualify ESP32-C6 separately from the beta installer

- **Status:** Accepted for build qualification. Hardware acceptance is pending.
- **Context:** The pinned SDK provides the C6 NimBLE controller, GPIO capabilities and 4 MB flash profile. The existing qualification verifier supports chip-specific image checks outside beta assembly.
- **Decision:** Add ESP32-C6 on `4m-dev-v2` with its own build identity and lock. Preserve runtime board templates and actual GPIO ownership checks. Keep the two-target beta manifest.
- **Evidence:** [C6 SDK settings, linker report and image checks](evidence/ESP32_C6_QUALIFICATION.md).
- **Consequences:** Hardware boot, radio, GPIO, OTA and resource headroom remain acceptance work before C6 installer inclusion.

## ADR-038 — Optional HTTP Request actions

- **Status:** Accepted and implemented in the prototype. Isolated hardware acceptance is pending.
- **Context:** Installations need to control LAN devices such as Tasmota or Shelly, call authenticated webhooks and send notifications (ntfy, Gotify) without a broker. GPIO, BLE and MQTT must stay independent of slow or failing endpoints.
- **Decision:** Add `http` as an action kind alongside GPIO and MQTT. A single optional worker and an eight-entry queue exist only while an enabled HTTP action is configured. The worker copies inline details or retains the immutable request under the access mutex. It prepares the private headers and expands the body outside the mutex, then rechecks the committed revision, freshness (two seconds) and Wi-Fi generation immediately before submission, and holds no lock during network I/O. It does not use the MQTT edit gate. Each request makes one attempt with redirects and replay disabled; HTTPS uses the certificate bundle with date verification. Requests are processed in queue order, so a slow request can make later ones expire.
- **Templates:** HTTP Body, HTTP custom header values and MQTT Payload automatically substitute `${event_id}`, `${credential}`, `${keypad}`, `${method}` and `${timestamp}` using backslash escaping (`\${...}`; `2k` backslashes yield `k` literal backslashes + expansion, `2k+1` yield `k` literal backslashes + literal `${...}`). HTTP header names, URL, MQTT Topic, Authorization and Bearer tokens remain strictly literal. Original UTC ingress time (`YYYY-MM-DDTHH:MM:SS.mmmZ`, empty when unavailable) is captured before queueing; credential and keypad labels resolve against the committed revision and matching association generation (with MAC fallback for keypads, Lock assignment label for Lock events, and `"Manual test"` with empty credential/keypad for Manual Test). HTTP Body and MQTT Payload offer explicit `text` (default) and `json` string escaping modes; JSON mode validates document structure and worst-case expansion against declared metadata limits. HTTP custom header values use Text substitution only and reject injected lines, control characters or forbidden headers. Saving and restoring reject unknown/malformed unescaped expressions and worst-case expansion overflow (2048 B HTTP body, 1024 B HTTP headers, 512 B MQTT payload). Earlier profiles with obsolete templates still load safely at boot while workers drop unexpandable requests before network submission.
- **Limits:** Count UTF-8 bytes before expansion. URL and headers each allow 1024 bytes, body allows 2048 bytes, and the request allows 3072 bytes combined. Up to 153 content bytes stay in the existing 208-byte target action record. Larger requests have one immutable allocation with their lengths and terminated strings. The committed profile, edit candidates, compact snapshots and active worker can retain the same allocation. The complete compact profile has a 24 KiB cap and shares NVS capacity with other configuration.
- **Profile admission:** Saved HTTP requests share an 8192-byte content limit across all actions, including disabled actions that retain private details. Reserve the worst-case SKAP space for the target's full board, output, keypad, credential, rule and action capacities, including maximum-length legacy MQTT fields. For each HTTP slot, add any bytes by which its v4 request fields exceed that slot's legacy MQTT allowance. Reject growth above either admission limit while checking the actual encoded size and NVS headroom separately. Load earlier valid profiles intact. While a budget is exceeded, that usage may stay level or decrease so an administrator can shorten or remove requests incrementally.
- **Persistence:** SKAP v5 stores action `escape_mode` in the existing action-option byte with zero extra wire bytes when any action uses JSON escaping; SKAP v4 writes 16-bit lengths and content bytes for Text-mode HTTP without JSON escaping; compatible GPIO and Text-mode MQTT profiles keep v2 output. Readers accept v1–v5 in place and normalize legacy v3/v4 MQTT `expand` flags to `text`. A saved v4/v5 profile requires firmware supporting that version. The manifest selects the authoritative bank even when an older image remains present. Ordinary backups omit private request fields. Restoring preserves the action IDs and assignments, with HTTP disabled pending re-entry.
- **Editor:** A revision-checked private read populates a single saved HTTP action, including `escape_mode`. Keep one unambiguous Bearer Authorization line in its existing packed SKAP headers and omit it from the editor response. Explicit token replacement generates the same wire header. None saves the supplied custom headers without generating one. The editor rejects ambiguous legacy Authorization values while the saved action stays executable. Ordinary listings and backups remain redacted.
- **Consequences:** The shared mbedTLS date check means MQTT over TLS also needs a valid clock. Firmware predating HTTP actions cannot read the HTTP history outcomes. Firmware predating Phase A cannot load an authoritative SKAP v4/v5 profile. Resource evidence: [HTTP action resource measurements](evidence/HTTP_ACTION_RESOURCES.md).

## ADR-039 — Flash is the access history archive

- **Status:** Implemented in `97e4715` on `feat/touch-beta`. Supersedes the RAM ring, memory gating of retention and ten-second batching in ADR-029. The SKAH slot format, retention choices, record contents and the zero-wait producer path are unchanged.
- **Context:** Every record was already persisted as its own `config`/`history` NVS slot (`r000`…`r127`), but the selected retention was also held in RAM (7,440/14,864/29,712 B for 32/64/128) only to serve eight-record pages. That ring was the largest retention-dependent heap consumer and blocked 64/128 on the ESP32 Relay.
- **Decision:** NVS is the only archive. RAM keeps the eight-entry queue (which is also the retry buffer: peek, write, then dequeue), a 1,024 B slot→ID index, the serial, clear cutoffs and counters. A page request allocates one temporary page buffer (about 2.5 KB) and reads only its own slots under the history mutex; a keypad-filtered page reads at most the retained slots. The worker persists within about 100 ms of the first queued record; failed writes stay queued and retry after ten seconds. Retention is only limited by NVS headroom.
- **Integrity and wear:** Each slot keeps its CRC and records are decoded and ID-checked on every read. Corrupt slots are reported as storage errors and not indexed. Writes remain one blob per record plus one serial per batch, the same per-record flash cost as before; retention is no longer rewritten per batch. NVS remains ordinary storage with its own wear leveling; no power-cut guarantee follows.
- **Capacity:** 128 records is the practical ceiling inside the shared 64 KB `config` NVS partition (each 248 B record uses about ten 32 B entries; the access profile banks need up to 24 KB). More records need a dedicated circular raw-flash partition with O(1) RAM (about 512 records per 128 KB); that is a partition-layout decision for the maintainer and is not implemented.
- **Consequences:** A record appears in the UI after it is persisted, not when queued. `pending_save` means the queue is not empty. `flush_interval_ms` is no longer reported. A failed clear can now be partial at record level and is reported as a storage error. Measured on the ESP32 Relay: idle free heap increased from about 40.4 KB to about 48.2 KB at retention 32, and retention 128 costs no additional heap.

## ADR-040 — Deterministic resource model and stabilization before Phase B

- **Status:** Accepted by the maintainer on 2026-12-05. It governs all resource work and the Phase B entry gate. The [resource stabilization plan](RESOURCE_PLAN.md) is the single execution plan.
- **Context:** An independent review of `97e4715` (2026-12-04) measured static and peak RAM on both targets. The fixed access profile accounts for 26,608 B (ESP32) and 17,392 B (C3). The lowest measured Relay minimum heap was 6,384 B, with an HTTPS action and three parallel API requests. The main avoidable cost is overlapping transient peaks, mostly web serialization during TLS. The review proposed dynamic profile sizing, lazy service lifecycles, incremental parsing and block-wise restore.
- **Alternatives:** Size the profile to its present elements. Create optional services on demand. Restructure configuration as a shared immutable revision. Keep fixed static capacities and remove avoidable peaks.
- **Decision:**
  1. The declared capacities remain unchanged: 128/64 credentials and 132/68 rules (ESP32/C3), 32 actions, 4 associations and 3 links. They use fixed static storage. Full capacity is the design and acceptance point. Credentials, rules and actions are not sized dynamically.
  2. The local authorization and output path never allocates heap. It never waits for network, flash or web clients.
  3. Services required by enabled features reserve their memory at boot. State needed during TLS stays static.
  4. Transient heavy operations are serialized where they conflict, as with the existing TLS gate. Each one is admitted only after an explicit memory check, and fails with a retryable error rather than exhausting the heap.
  5. Responses that grow with configuration, devices or history stream through bounded buffers. The UI re-reads configuration only when `revision` changes.
  6. Resource work does not change SKAP, SKAH, NVS keys, the partition layout or the wire protocol. Application-only OTA rollback stays valid.
  7. An optimization beyond the plan requires a measured failure against its acceptance criteria. Reserve measures follow the plan's fixed order. A capacity or feature limit on a target is a maintainer product decision.
  8. Each new feature, starting with Phase B, declares its static RAM, its peak per operation and its task or stack changes. It must pass the acceptance scenario again.
- **Rationale:** Fixed storage is predictable, does not fragment and cannot fail at runtime. A system that must work when full gains no guaranteed margin from dynamic sizing. Removing overlapping peaks and refusing heavy work cleanly improve the worst case at low complexity.
- **Evidence:** [Resource plan](RESOURCE_PLAN.md) · [Touch stability investigation](evidence/TOUCH_STABILITY_INVESTIGATION.md) · [RAM audit](evidence/RAM_EFFICIENCY_AUDIT.md) · [Firmware stability](evidence/FIRMWARE_STABILITY.md).
- **Implementation note (2026-12-05, technical lead):** Device measurements put one TLS handshake at about 30 KB on the ESP32 and 25 KB on the C3, against about 39/50 KB of loaded idle heap. Fixed memory thresholds would therefore admit almost nothing during TLS. Decision 4 is implemented as serialization through the TLS gate, without thresholds:
  - Heavy web reads try-acquire the gate for their duration and get a retryable `503` if it is busy. They are the full and configuration views, history, backup export and the keypad snapshot. The UI retries them.
  - Configuration writes are refused while the gate is held.
  - HTTPS actions and cloud setup wait on the gate, so they are never refused for a read.

  The C3 also caps dynamic Wi-Fi RX buffers at 12, because a measured RX burst during a handshake drained its heap (decision 7). Evidence is in the [implementation status](history/IMPLEMENTATION_LOG.md#closed--resource-stabilization-adr-040).
- **Consequences:** Lightly configured devices keep less idle heap than dynamic sizing would give them. This is accepted in exchange for predictability. Under load, heavy interface or setup operations may be refused and must be retried. Local access is never affected. Phase B starts only after the plan's entry conditions are met.
- **Closure (maintainer decision, 2026-12-05):**
  - **Stabilization is closed with recorded residual issues.** The acceptance results are split into a realistic profile and an extreme-stress profile ([resource plan](RESOURCE_PLAN.md#acceptance-profiles)).
  - **Results:**
    - The realistic profile passes all criteria on the ESP32 and on the C3 with MQTT disabled.
    - The C3 with MQTT enabled fails criteria 3 and 4 (residual R1).
    - Under extreme stress, both targets keep the required behavior (no reset, zero local-path allocation failures, retries succeed), with heap minima recorded as observations (R2).
    - No unmet criterion is declared passed.
  - **Reserve measures.** S3.1 is not executed as a standalone increment; its content moves into Phase B ([ADR-041](#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract)). S3.2 and any further Wi-Fi, BLE or IRAM tuning are excluded.
  - **Phase B entry gate.** Entry condition 2 is replaced by this closure. Phase B must not increase net static RAM and re-runs both profiles on both targets.
  - **Persistence.** Decision 6 bound resource work only; Phase B extends SKAP under ADR-041.

## ADR-041 — Phase B: access schedules, conditional actions and action engine contract

- **Status:** Accepted as the official direction by the maintainer on 2026-12-05. Functional decisions D1–D5 are resolved in the [Phase B design](PHASE_B_DESIGN.md#9-functional-decisions-resolved-on-2026-12-05).
- **Context:**
  - **Scope.** The maintainer defined Phase B as access schedules, timezone-based authorization, decision/reason substitutions and denied-access actions.
  - **Engine reviews.** Two independent reviews of the action engine ([evolution assessment](history/ACTION_ENGINE_EVOLUTION.md) and the Astra review) agree on three points:
    - The architecture is sound: verified event, pure evaluator, bounded plan, prevalidating executor, asynchronous workers.
    - It must not be rewritten.
    - Its avoidable cost is that every caller reserves the generic 128-entry plan (2,608 B) and 536 B report. Manual Test allocates the plan from the heap for one action.
  - **Other findings:**
    - Rules are oversized for the native profile.
    - The observation cache stores fields it never reads.
    - HTTP actions recheck freshness before waiting up to 30 s for the TLS gate.
- **Decision:**
  1. **Conditional actions.** Each action assigned to a credential or Lock rule gets a condition: OK only (default, today's behavior), KO only, or always.
     - Verified denials of known credentials run their KO/always actions: disabled, outside schedule, or no valid clock.
     - Unknown, unverified, invalid, unbound and stale events never run actions.
     - Conditions apply to every action kind alike, with one general UI warning for non-OK conditions. A webhook can open a door as well as a relay.
     - The per-event maximum stays 4, as derived from the model, and is fully recorded by the unchanged SKAH history.
  2. **Schedules.** Up to 4 schedules × 4 weekly windows, referenced by credentials. Since the Lock amendment below, the Lock button is a credential and takes schedules, conditions and single use like any other. They are evaluated in the local path from the ingress wall time with a configured POSIX TZ, without allocation. Without a valid clock, scheduled credentials fail closed (`no_clock`). LAN NTP is unauthenticated, and this is documented.
  3. **Variables.** `${decision}` and `${reason}` are captured at dispatch and never recomputed by a worker.
  4. **Engine and memory.**
     - Keep the planner, executor and workers.
     - Plans and reports use caller-owned fixed buffers sized by contract: generic 128, native event 4, Manual Test 1 (no heap).
     - Compact the in-memory rule record (56 → 48 B, B2a) keeping `priority` and the full generation; `schedule` and `conditions` later fit in its padding (40 B was set aside: it needs a union and bit packing, see the Phase B design).
     - Compact the observation cache.
     - Resize stacks only from measurement.
     - The executor accepts only ALLOW plans and known-credential denial plans produced by the evaluator.
  5. **Network deadline.**
     - The HTTP worker acquires the TLS gate before its final revision, deadline, Wi-Fi and health recheck, and transmits while holding it.
     - An HTTP action must start within 10 s of its event; otherwise it is dropped, never sent late.
     - MQTT keeps 2 s.
  6. **Persistence** (amended by [ADR-042](#adr-042--no-backward-compatibility-before-the-first-public-release) on 2026-12-06: the conditional v6 writer and the downgrade guarantees below are superseded).
     - SKAP v6 is written only when a profile uses schedules or non-OK conditions; otherwise output stays byte-identical.
     - SKAH, the partition layout and the existing NVS keys are unchanged; the timezone uses a new key.
     - Rollback to an older image with a v6 profile fails safe: `storage_error`, inactive outputs, untouched banks.
  7. **Budget.** Net static RAM delta ≤ 0 B on both targets, verified by an ELF comparison in each increment. No new heap in the local path and no new task.
  8. **Out of scope.** Negative LED/beep feedback on the keypad stays out until a dedicated experiment proves it feasible.
- **Rationale:** Phase B must change the evaluator, the rule record and the persistence format anyway. Batching the engine compaction with it pays the local-path re-validation once, and the result is RAM-negative. The per-assignment condition reuses the existing rule and action model instead of adding a second rule class.
- **Consequences:**
  - The executor's ALLOW-only rule is widened to known-credential denials. Responsibility for KO/always assignments lies with the administrator.
  - Downgrading after using Phase B features requires removing them first, or restoring a backup. Superseded by ADR-042: a downgrade across a format change is unsupported before the first public release.
  - Physical acceptance is concentrated in one campaign at the end (B6).
- **Lock amendment (maintainer request, 2026-12-06):**
  - **Change.** The Lock button is the keypad's credential with method `NONE` and reference 0, instead of a separate Lock rule class. It gets enable/disable, a schedule, single use and per-action OK/KO/ALWAYS conditions through the same evaluator, rule, editor and persistence paths as other credentials.
  - **Lifecycle.**
    - Each associated keypad gets one Lock credential ("Lock button", enabled, no actions) at association, profile reset and restore.
    - It cannot be deleted; it can be disabled or emptied.
    - Reassociation drops it with the keypad's other credentials and creates a fresh one.
  - **Behavior.**
    - Enabled with no actions: the Lock has no rule, so a press is recorded as `no_rule` and runs nothing (corrected by the closure amendment below).
    - A press on a keypad without a Lock credential is `no_rule`, as before.
    - A disabled or out-of-schedule Lock is a verified denial of a known credential, so only its KO/ALWAYS actions run.
  - **Capacity.**
    - `SKAC_MAX_CREDENTIALS` = personal capacity + one Lock slot per keypad. Lock slots never consume personal capacity.
    - Rules: one per credential, so the total count is unchanged.
  - **Rule record.** It no longer carries keypad, generation or event kind: 48 → 32 B.
  - **Measured static RAM** against the clock checkpoint: ESP32 −1,952 B, C3 −928 B.
  - **Security note.** Anyone at the keypad can press Lock. A single-use Lock can be consumed, and its KO/ALWAYS actions triggered, by whoever is standing there. See [SECURITY.md](SECURITY.md).
- **Closure amendment (maintainer, 2026-12-06).** Details in the [Phase B design, section 13](PHASE_B_DESIGN.md#13-closure-corrections-2026-12-06).
  - **Keypad suspension replaces `revoke_keypad`.** One persistent flag per keypad. A suspended keypad's events are identified and recorded (`keypad suspended`, decision 10) but run no action, KO/ALWAYS included, and consume no single-use credential. Credentials, enable flags, schedules, rules and the association are unchanged. No per-credential state is added. Suspension does not solve reference reuse: the administrator checks the mappings before resuming.
  - **`no_rule`** means no enabled rule for the credential. Conditions and filtered (disabled) actions or outputs never change the authorization result: an authorized credential with only KO actions is `allowed` with nothing to run, and a single-use credential is consumed at its first authorized event.
  - **Single use** is not consumed when the access could not run (OTA pause, disarmed or faulted executor, `storage_error`). Markers record the profile generation; an unreadable marker counts as consumed.
  - **Time zone.** Strict POSIX validation; an unreadable or unapplied rule leaves local time unknown (`no_clock` for scheduled credentials) instead of UTC. Browser-derived rules for zones with year-dependent transitions are approximate and flagged; no time zone database.

## ADR-042 — No backward compatibility before the first public release

- **Status:** Accepted by the maintainer on 2026-12-06. Amends ADR-041 decision 6 and its downgrade consequence. Drops increment B2b and closes the B2b preparation decisions DEC-1 to DEC-4.
- **Context:**
  - SKAC is not released or distributed. The only installations are the two bench boards.
  - Compatibility between development builds already costs code and test effort: v1–v5 readers, a minimum-version writer and legacy JSON readers. The B2b preparation would have added more: a rollback test, a storage lock and a capability gate. None of it protects a user.
- **Decision:**
  1. **Until the first public release, persisted formats carry no compatibility obligation between development builds.** This covers SKAP, the JSON backup and NVS keys. The firmware gets:
     - no automatic migration;
     - no writer for older versions;
     - no downgrade mechanism;
     - no UI for older configurations;
     - no code ahead of the feature that uses it;
     - no test campaign dedicated to pre-release compatibility.
  2. **Unchanged guarantees:**
     - security and data integrity;
     - rejection of unsupported configurations;
     - determinism;
     - resource sustainability (ADR-040 and the resource-aware increment rules).
  3. **One format at a time.**
     - The firmware writes and reads only the current SKAP version.
     - Anything else fails closed: `storage_error`, empty policy, inactive outputs, untouched banks.
     - The JSON backup reader refuses unknown members, so no restriction is dropped silently.
  4. **Fields land with their feature.** New persistent fields are introduced in the increment whose evaluator enforces them, so the format version is the capability gate.
  5. **Format changes on the bench.**
     - Reconfigure the boards, or restore a compatible backup.
     - Every overwrite or erase of stored data still needs the maintainer's explicit authorization.
  6. **From the first public release, backward compatibility becomes a requirement.** Its policy (reading released formats, migration, downgrade) is designed before that release, for released formats only.
     - **Precision (maintainer, 2026-12-07).** The private release `v0.1.0-beta.1` does not start this obligation. It starts with the first release to external users.
- **Consequences:**
  - B2b is dropped. B3 introduces SKAP v6 (schedules) and B4 SKAP v7 (conditions); see the [Phase B design](PHASE_B_DESIGN.md#7-persistence-adr-042-no-compatibility-before-the-first-public-release).
  - The existing pre-release compatibility code is removed:
    - with the B3 codec rewrite;
    - or, for paths outside the codec, after a read-only bench check and maintainer authorization.
  - Each removal's saving is measured before it is counted.
  - The anticipatory v6 reference fixture and the compatibility test were removed. The multi-version golden digests stay until the B3 codec replaces them with one current-format golden.
- **Implementation amendment (2026-12-06, Phase B candidate):**
  - One SKAP v6 carries all Phase B fields (schedules, single use and conditions). It is the only version written; golden digests are v6 only.
  - **Exception to decision 3:** the decoder keeps its read-only v1–v5 branches, which decode with every Phase B field at its default. Without them the two bench boards would need a profile replacement whose JSON backup omits HTTP action secrets, so full restoration could not be shown beforehand. The readers add no writer, migration or UI; they are removed with the general legacy cleanup, which the maintainer kept out of Phase B scope.
  - The JSON backup moved to schema 5 (closed root members, `schedules` required). Older firmware refuses schema 5 and SKAP v6, so a backup containing restrictions cannot be applied without them.
  - The time zone uses NVS key `wifi/timezone`; single-use consumption markers use namespace `skac_used`.
- **Legacy removal (2026-12-06, Phase B closure).** The decision 3 exception is closed; there is one format at a time again.
  - **Removed:**
    - the SKAP v1–v6 decoder branches; the format is now v7;
    - the JSON "state" profile reader and erase, plus the `storage_legacy` status;
    - history record v1/v2 decoding (v3 only);
    - skac_config schema 1;
    - the touch `pair`/`name` legacy reader;
    - device-settings backup schema 1 in the firmware and the UI;
    - JSON profile schemas below 6, which also had board-template-schema-3 outputs;
    - board template schemas 2–3;
    - compact backup versions 1–6 in the UI.
  - **Kept as live state:** the touch `candidate` key.
  - **Rejection.** Every older format fails closed:
    - a stored profile → `storage_error` with inactive outputs;
    - a backup or template → refused before any write.

    The UI tells the administrator the file comes from an older firmware.
  - **Bench transition (procedure).** The two bench boards are reconfigured from host-converted schema 6 documents through the restore API (no firmware migration). HTTP request details are re-entered from the admin API, kept in memory only. A Bearer token cannot be read back: by maintainer decision (2026-12-06), those actions are restored disabled, with authentication None, and the maintainer re-enters the token. Wi-Fi, MQTT and keypad associations are outside SKAP and are not touched.
  - **Format change and boot confirmation (2026-12-06).** The first bench attempt showed that an image which cannot read the stored profile could never be confirmed. Edits were refused while the image awaited verification, confirmation needed a healthy (readable) profile, and the boot check gave up after 10 s. The next reboot would roll back, onto a restored profile the old image cannot read. Now:
    - edits during the startup check are allowed only while the stored profile is unreadable (`storage_error`); otherwise they still wait, so a rollback finds the previous profile;
    - the boot check keeps polling and confirms the image once local services are healthy, for example right after the restore;
    - without a restore, a reboot still rolls back to the previous image and its intact profile.
  - **Precision (2026-12-06).** A pre-manifest JSON profile (NVS key `state`) is no longer read. Without a manifest the controller starts with an empty profile, not `storage_error`. No installation stores one: the bench boards use the manifest.
- **Phase B closure format (2026-12-06).** SKAP v8 and JSON profile schema 7 (keypad `suspended`, credential `rule_enabled`) replace v7/schema 6, under the same one-format rule. The bench boards are reconfigured with the same procedure.

    This is not a migration: it is the recovery path decision 5 needs.

## ADR-043 — The web installer is a GitHub Pages site built from each release

- **Status:** Accepted by the maintainer on 2026-12-07.
- **Context:** BBB, the project baseline, publishes its browser installer on GitHub Pages and links it from the README. SKAC copied the installer page but delivered it as an archive to serve on localhost, a development workaround that was never agreed as the product. The first private release also left the S3, C6 and C5 images out.
- **Decision:**
  1. The web installer is a GitHub Pages site linked from the README: https://robertoamd90.github.io/switchbot-keypad-access-control/. It installs all five compiled chips; ESP32-S3, ESP32-C6 and ESP32-C5 are marked as not yet tested on hardware.
  2. Each release carries ten files: one full image (written from `0x0`) and one application-only OTA image per chip.
  3. Publishing a release rebuilds the site from those ten files after checking them against the tagged source (`pages.yml`, deployment pattern from BBB). The installer writes the same full image the release offers.
  4. A full image covers the settings partitions with erased flash, so the installer always erases saved settings, including Wi-Fi. Updates use the OTA image from **System → Firmware**.
- **Consequences:**
  - Pages must be enabled for the repository; with a private repository this depends on the GitHub plan, and the site is reachable by anyone with the link.
  - `v0.1.0-beta.1` predates this tooling and keeps its assets. `v0.1.0-beta.2` is the first release in this format, with the same firmware code.
  - Device-side update from the release (BBB's OTA mirror) is not part of this decision; it is a separate firmware feature with a resource cost to measure.


## ADR-044 — The setup AP opens only on deliberate request

- **Status:** Accepted by the maintainer on 2026-12-13.
- **Context:** The Wi-Fi code inherited from BBB reopened the setup AP whenever the station lost its network, even with the AP disabled. The 2026-12-13 security review showed the risk: anyone in radio range who forces a disconnection (deauthentication on a network without 802.11w, or a router outage) gets an AP with the published factory password and, with authentication off by default, full control of the controller, its outputs and its actions.
- **Decision:** Losing the station connection never opens the setup AP. The AP opens only:
  1. on first setup, when no Wi-Fi network is saved;
  2. while the **Access point** setting is enabled;
  3. from the web interface (**Start AP**, clearing Wi-Fi);
  4. when the board template's recovery button is held for three seconds.
- **Consequences:**
  - A controller whose saved network becomes unusable (changed password, new router) is reachable again only through the recovery button. A board without a button needs a USB reinstall, which erases its settings, or the AP setting enabled beforehand.
  - Local credential processing and GPIO actions are unaffected; network actions wait for the station as before.
- **Related hardening from the same review:**
  - Every `/api/` request must name the controller in its Host header: its station IP, `192.168.4.1`, its `skac-xxxxxx` hostname or one optional name set under **System → Wi-Fi & AP** (for example a local DNS record). A page that rebinds its own DNS name to the controller cannot use the API. Opening the controller by IP always works.
  - A saved MQTT password is reused only for the same host, port and TLS choice, and a saved Bearer token only for the same URL. Changing the destination requires entering the secret again, so a configuration change cannot send a stored secret elsewhere.

## ADR-045 — Access profiles and per-keypad Default access

- **Status:** Accepted by the maintainer on 2026-12-17. It replaces the per-credential rule record and the credential schedule of [ADR-041](#adr-041--phase-b-access-schedules-conditional-actions-and-action-engine-contract), and adds a domain to [ADR-033](#adr-033--four-configuration-domains). The other ADR-041 semantics stay in force: conditions, known-credential denials, single use, suspension, the per-event maximum of four actions, and the network deadlines.
- **Context:**
  - Every credential carries its own actions, conditions and schedule. Installations configure the same combination many times and maintain it credential by credential.
  - A credential added in the SwitchBot app runs nothing until it has been used once and then configured in SKAC.
  - The per-credential rule costs 32 bytes per slot of static RAM: 68 slots on the C3 (2,176 B) and 132 on the ESP32 (4,224 B), whether used or not.
- **Decision:**
  1. **Access profiles.**
     - Up to 16 profiles, shared by all keypads.
     - Each profile has a name, up to four actions with an OK, KO or ALWAYS condition each, and an optional schedule.
     - Profiles replace the per-credential rule. The schedule moves from the credential to the profile.
  2. **Credentials.** Each credential, Lock button included, keeps its name, enabled flag and single use. It references exactly one profile or none.
  3. **Evaluation of a credential with its own entry.** The evaluator uses that entry's profile:
     - a disabled credential is a known denial and runs the profile's KO and ALWAYS actions;
     - outside the profile's schedule, or without a valid clock, it is a known denial as well;
     - with no profile, or a profile without actions, the result is `no_rule` and nothing runs.
  4. **Default access, per keypad.**
     - **Settings.** One profile, or none, which means off. A type filter selects PIN, fingerprint and NFC; all three are selected when it is enabled.
     - **When it applies.** Only to verified, fresh credential events of a bound, non-suspended keypad, when the credential has no entry of its own and its type is selected. It never applies to the Lock button.
     - **Effect.** The default profile's schedule and conditions apply as they would to a credential of its own. Outside the schedule, or without a valid clock, the result is a known denial that runs its KO and ALWAYS actions. Single use does not exist for the default.
     - **Nothing is written to the credential.** It still appears on its keypad page, ready to be named. Changing or turning off the default immediately changes what its unconfigured credentials do.
     - **Off.** Exactly the former behavior: `unknown_credential`, nothing runs.
     - **Own entries always win.** A credential with an entry of its own never falls back to the default, whether that entry is disabled, outside its schedule or has no profile.
     - **Following Default access** (maintainer decision 2026-12-17). A saved credential, never the Lock button, may select "Default access" instead of a profile. It keeps its own name, enabled flag and single use, and otherwise behaves like an unconfigured credential of its keypad: it uses the current Default access profile when Default access is on and selects its type, and runs nothing otherwise. Changing the keypad's default changes it too. The editor preselects this choice when it opens a credential that Default access covers. It is stored as a reserved value of the existing profile byte, so it costs no memory.
  5. **Referential integrity.**
     - A profile referenced by a credential or by a Default access cannot be deleted. The error names its users.
     - An action used by a profile cannot be deleted.
     - When an output's wiring changes, the credentials whose profile uses it are disabled and Default access that points to such a profile is turned off. This keeps the existing explicit revalidation after wiring changes.
  6. **Templates.** `${profile}` expands to the name of the profile that planned the action, and is empty for Manual Test. History marks events that ran through Default access.
  7. **Interface.**
     - **Navigation:** Keypads, Profiles, Actions, Outputs, History, System.
     - **Profile page:** it lists the credentials that use the profile, grouped by keypad, and the keypads that use it as Default access.
     - **Keypad page:** a Default access box above the credential list.
     - **Credential editor:** name, enabled, single use and the profile.
     - **Delete mapping:** while Default access is on, it warns that the credential falls back to the default.
  8. **Persistence.** One new compact format and JSON schema are written and read. Earlier profiles fail closed under [ADR-042](#adr-042--no-backward-compatibility-before-the-first-public-release), with no migration. Wi-Fi, MQTT, authentication and keypad associations live in separate stores and are kept. The board template is part of the access profile and must be restored too (corrected 2026-12-27).
  9. **Budget.**
     - Estimate before measurement: 16 profiles of about 44 B replace the rule array, about -1.4 KB of static RAM on the C3 and about -3.4 KB on the ESP32. The same saving applies to the transient settings copy made during a save.
     - The worst-case compact profile shrinks by about 1.2 KB on the C3 and 2.9 KB on the ESP32. Default access costs two bytes per keypad.
     - Each increment measures the ELF against the v0.1.0-beta.4 baseline.
- **Consequences:**
  - The ADR-041 invariant "unknown credentials never run actions" gains one exception: Default access enabled for that keypad and credential type.
  - With Default access on, anyone who can add credentials to the keypad grants the default profile: that is, whoever controls the SwitchBot account, its shared members included. The Default access box states this.
  - Deleting a credential's own entry while Default access is on returns that credential to the default. To block someone, disable their entry or remove the credential in the SwitchBot app.
  - Wrong PINs and unrecognized fingerprints never reach the controller, because the keypad rejects them itself. A default KO action therefore reports only accepted credentials that the profile denies, such as those outside its schedule.
  - Existing controllers must be reconfigured after the update. Bench boards are rebuilt by hand. The production gate is rebuilt through the API from a configuration captured before the update, after the maintainer approves the proposed profiles.

## ADR-046 — MQTT payloads match the HTTP body

- **Status:** Accepted (maintainer decision 2026-12-27) and implemented. Hardware measurements are pending.
- **Context:** MQTT payloads used the same `${...}` engine as HTTP bodies, but were limited to 95 bytes on a single line, with 512 bytes after expansion. A readable multi-line notification did not fit.
- **Decision:**
  - **Limits.** An MQTT payload allows 2048 UTF-8 bytes before and after expansion, with line breaks and tabs, like the HTTP body. The topic stays literal and at most 63 bytes.
  - **Storage.** Payloads up to 91 bytes stay in the 208-byte action record. Longer ones use the immutable, reference-counted allocation of HTTP requests, shared by the committed profile, edit candidates and snapshots.
  - **Admission.** Long payloads count toward the existing 8192-byte content limit, so the worst-case resident allocation does not grow. They also use the same 24 KiB profile reservation.
  - **Persistence.** SKAP v10 writes the payload with a 16-bit length, like the HTTP fields, and GPIO actions no longer carry empty topic and payload fields. SKAP v9 profiles and `.skac` backups are refused (ADR-042). JSON schema 8 is unchanged.
  - **Publishing.** `mqtt-output` expands the payload into a temporary allocation of its exact size while it holds the edit gate, which also keeps the saved payload alive. If that allocation fails, the message is dropped and counted.
- **Alternatives:** Keeping v9 with a second length form for long payloads would have spared reconfiguration. The maintainer rejected it on 2026-12-27: before the first stable release a linear format matters more. Enlarging the inline buffer costs 32 times the added size in every settings copy (62 KB for 2048 bytes) and does not fit the ESP32-C3.
- **Consequences:** After the update the access configuration must be restored from a readable JSON export made before it; a v0.1.0-beta.6 export restores unchanged (host check). HTTP request details, and credentials and Default access that drive outputs, need review and re-enabling ([procedure](BETA_QUICKSTART.md#updating-across-incompatible-versions)). Unlike HTTP requests, MQTT payloads are not private: they stay in action lists and ordinary backups. On 128-credential targets the profile reservation leaves about 6 KB for HTTP content and long payloads together. Evidence: [MQTT payload resources](evidence/MQTT_PAYLOAD_RESOURCES.md).
