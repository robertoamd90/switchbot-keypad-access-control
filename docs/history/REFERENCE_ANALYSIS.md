# Pinned reference analysis — Phase 0

This is the pinned Phase 0 analysis, retained without repeating its research. Actual later reuse now includes Wi-Fi/AP/auth and HTTP helpers/CSS (P-019); current scope and implementation evidence live in V1_RECOVERY_PLAN.md and IMPLEMENTATION_STATUS.md. Earlier import recommendations are historical evaluations, not a bar to the current BBB baseline.

Inspected 2026-11-27. Findings describe static source/metadata inspection, not SKAC execution, hardware compatibility or a complete upstream audit. All repository paths below refer to these exact pins. No reference source or tests were imported in Phase 0. Subsequent audited BBB console adaptation is recorded in PROVENANCE.md and THIRD_PARTY_NOTICES.md.

## Immutable inventory

| Reference | Ref observed | Commit |
| --- | --- | --- |
| [BBB](https://github.com/robertoamd90/blu-button-bridge/tree/bf5822b2f4822e2722da7d9a2818482e5dfdd87b) | main | `bf5822b2f4822e2722da7d9a2818482e5dfdd87b` |
| [A original](https://github.com/pierluigizagaria/switchbot-keypad-bridge/tree/87471f2c986f09b6415f472be1ee4be6d68117cf) | main | `87471f2c986f09b6415f472be1ee4be6d68117cf` |
| [A2 main](https://github.com/robertoamd90/switchbot-keypad-bridge/tree/87471f2c986f09b6415f472be1ee4be6d68117cf) | main | `87471f2c986f09b6415f472be1ee4be6d68117cf` |
| [A2 GCM](https://github.com/robertoamd90/switchbot-keypad-bridge/tree/87470f81156fb85c347efa10d7f79adde7ea5ffd) | feat/keypad-gcm | `87470f81156fb85c347efa10d7f79adde7ea5ffd` |
| [A2 experimental](https://github.com/robertoamd90/switchbot-keypad-bridge/tree/85b97a4234d0bc01f40601e71da5e1af88829a53) | feat/keypad-gcm-experimental | `85b97a4234d0bc01f40601e71da5e1af88829a53` |
| [A2 investigation](https://github.com/robertoamd90/switchbot-keypad-bridge/tree/ec071cbc90956984e797eee9af53ed53a77469fc) | feat/keypad-gcm-investigation | `ec071cbc90956984e797eee9af53ed53a77469fc` |

GitHub metadata reports BBB GPL-3.0; its root LICENSE contains GPL v3 and README states GPL v3. A and A2 report `license: null`; no root license or COPYING file was found in their inspected trees. This means no explicit reusable software grant was detected, not proof about all possible external grants. Seek written clarification before incorporating affected material. A2 metadata identifies it as a fork of A; SKAC is not a fork.

## BBB component inventory

Dependency edges below are from component CMakeLists and manifests; transitive packages still need license/security review before reuse. Decisions are proposed adaptation scopes, not completed reuse.

| Candidate | Verified implementation/dependencies | SKAC disposition |
| --- | --- | --- |
| wifi_manager | esp_wifi, esp_event, esp_netif, NVS, cJSON; also gpio_manager and ble_access; AP/network config and scan lifecycle | Adapt provisioning UX and lifecycle after separating hardware and BLE policy; no network workflow may suspend runtime keypad service |
| mqtt_manager | espressif/mqtt, cJSON, NVS; fixed action/subscription limits, operation mutexes | Adapt optional output worker/config; bound enqueue and never await broker in access task; no remote authorization by default |
| gpio_manager | esp_driver_gpio, esp_system, NVS, cJSON, board_config; action array and static restore timers plus LED/button handling | Adapt scheduling concepts only after splitting hardware validation from action execution; replace board whitelist and implicit system pins |
| web_manager | esp_http_server/client, esp-tls, NVS, cJSON, app_update; depends directly on Wi-Fi/MQTT/GPIO/board/BLE/console/OTA/auth modules | Adapt embedded UX/REST patterns; reduce feature coupling and centralize mandatory authorization and safe DTOs |
| auth_manager | esp_http_server, cJSON, FreeRTOS, NVS, mbedtls; optional enabled flag, SHA-256 password verifier | Redesign secure defaults and verifier/session/transport policy; do not adopt as-is |
| console_manager | log hook with RAM ring, 48 lines of 160 bytes; cursor-based extraction | Good small reuse candidate after file rights check, redaction and bounded SSE client policy; not access history |
| ota_manager | app_update, HTTP client, esp-tls, mbedtls, NVS, esp_timer/system, Wi-Fi; persisted jobs, bounded attempts and download digest | Adapt manifest/integrity/job concepts; add target/layout/schema validation, signing trust and rollback tests |
| system_runtime | Wi-Fi/MQTT/GPIO status wiring | Replace with SKAC composition lifecycle; avoid network state determining access readiness |
| board_config | Compile-time profile choice and hard-coded pin/polarity allowlists | Replace with target capability validation + runtime hardware data |
| ble_access | bt/NimBLE, mbedtls, esp_security, timers, NVS; directly depends on GPIO/MQTT | Do not reuse device/parser/authorization path; Shelly button scanning is a different protocol and coupling model |
| main/app_main.c | NVS startup, component init, pending OTA short-circuit | Rework: no indiscriminate erase on NVS version/full-page errors; local startup and explicit maintenance policy |
| scripts + site | idf-target.sh, boards-lib.sh, package-release.sh, generated OTA profile, ESP Web Tools-oriented site assets | Adapt packaging/installer concepts by SoC/flash/layout; preserve notices and audit third-party browser assets before import |
| .github/workflows/pages.yml | Pages deployment on published release or manual dispatch; artifact digest metadata | Concept reference only; no equivalent publishing workflow enabled in bootstrap |

### Dependency and baseline evidence

`main/idf_component.yml` declares IDF >=4.1.0, but this is not a tested compatibility range. Both `dependencies.lock.esp32` and `.esp32c3` resolve IDF 6.0.0, espressif/mqtt 1.0.0 (declared IDF >=5.3) and espressif/cjson 1.7.19~2 (IDF >=5.0). Manifests use ^1.0.0 ranges for MQTT/cJSON. Native dependencies include FreeRTOS, bt, NVS, esp_driver_gpio, esp_http_server/client, esp-tls, app_update, esp_timer and mbedtls. Lock exact dependencies when SKAC adopts them and audit package licenses; GPL at the application root does not replace transitive notices.

BBB README and generated configs target IDF 6.0. NimBLE central/observer are enabled in the C3 config; peripheral/broadcaster are disabled. This supports a 6.0/NimBLE starting hypothesis, not keypad server compatibility. M1 must exercise needed server/advertising and possible provisioning client roles on both SoCs. v5.5 is a candidate fallback with its own official NimBLE support, but BBB's >=4.1 manifest alone cannot justify a downgrade or an older SDK claim. Check current supported patch/security status before locking M1.

### Board-specific constraints

`config/boards.json` ties ESP32 DevKit V1 and ESP32-C3 SuperMini to kconfig symbols, build directories, installer identities and board-named OTA/full assets. `board_config/Kconfig` requires one of those compile-time profiles. `board_config.c` hard-codes LED/button pins and polarity plus action whitelists (ESP32 LED 2/button 0; C3 LED 8/button 9). `gpio_manager` trusts this board abstraction for allowable output pins. `ota_manager/CMakeLists.txt` generates a release profile from the board catalog. These facts explain why SKAC must change firmware identity and runtime hardware selection together, rather than merely expose a new pin field.

BBB's partition table targets 4 MB and two OTA app slots (`0x1F0000` each); no dedicated history partition. C3 config disables bootloader application rollback. Do not inherit memory assumptions or claim rollback from the presence of dual slots. SKAC's final flash minimum/history/security layout remains open.

### Security and testing gaps relevant to reuse

`web_manager.c:handle_with_auth` challenges only when auth is enabled (while manager failure itself challenges). `auth_manager.c` starts with zeroed config, stores an unsalted SHA-256 verifier and its backup helper includes that verifier. SKAC requires mandatory ownership/authentication, a reviewed password KDF and secret-free ordinary backups. `main/app_main.c` erases NVS on selected initialization errors; SKAC needs safe recovery that preserves security boundaries.

`wifi_manager.c` calls BLE scan stop/start in a network workflow. Blocking mutex operations exist in MQTT/action managers. These require call-path review; their existence does not prove every upstream event is blocked, but they cannot be assumed safe on SKAC's deadline path. Review OTA digest trust separately from signature authenticity. Only a Pages workflow and no dedicated test-named source files were found in the inspected BBB tree; its validation documentation is a useful checklist, not evidence of a reusable automated unit-test suite or multi-target build CI. No BBB builds/tests were run in Phase 0.

## A2 branch purposes and divergence

GitHub compare metadata against pinned main: `feat/keypad-gcm` is 6 commits ahead/0 behind; experimental is 1 ahead/2 behind; investigation is 28 ahead/2 behind. The branches were unprotected at inspection. Names and protection do not establish authority.

- **main:** identical tip to original main at this snapshot. Baseline ESPHome-oriented implementation; not a licensed code source for SKAC.
- **feat/keypad-gcm:** focused standalone session handler, short-tag verifier, configuration conflict handling, session host tests and compatibility/security documentation. Changed 16 files relative to main; claims functional Touch support in upstream documentation. Most plausible focused *research candidate*, not a selected production authority.
- **feat/keypad-gcm-experimental:** mostly a GCM task specification (`docs/CODEX_KEYPAD_GCM_TASK.md`) and removal of three log lines; no focused session handler delta comparable to the GCM branch. A plan and historic branch, not a finished implementation.
- **feat/keypad-gcm-investigation:** larger diagnostic/research line (28 changed files), pairing/physical-lock probes, protocol notebook, analyzer and test work. Useful evidence trails, not interchangeable with the focused handler. Historical documents contain unresolved hypotheses and reported upstream results; do not combine them into one claim of verified behavior.

The maintainer must confirm the authoritative research branch/capture set before M3. Preserve separate pins and classify any hardware claim as upstream-reported until independently reproduced.

## Cryptographic source findings

At the focused GCM pin, `aes_ctr.cpp:aes_gcm_decrypt_verify_prefix` computes a full tag, compares only the received two-byte prefix in constant time and clears failed plaintext. Another decrypt helper returns success without authenticating the received tag; it must not be mistaken for authorization-safe verification.

`gcm_session.cpp` binds connection and slot, generates a fresh nonce at session opening, validates lengths/commands, caches the latest exact duplicate, bounds session duration/polls/failures and completes the action after a valid poll and disconnect. It verifies the request before using decoded action data. These are useful research observations, not a full security proof or permission to copy the state machine.

Critically, the same current key/nonce is used for incoming request decryption and reply encryption, with empty associated data; the nonce increments afterward. Two header bytes carry a truncated 16-bit tag. The branch README explicitly acknowledges the cross-direction nonce reuse and limited forgery resistance. A naive independent-guess estimate of 1/65536 is not a valid overall security bound when nonce reuse and GCM algebraic attacks are in scope. RAM throttling and parser checks do not repair the primitive's security assumptions or prove cross-reset replay resistance. Do not claim full AEAD or production-grade authentication.

`tests/gcm_session_test.cpp` substitutes deterministic crypto doubles and RNG; it exercises session policy, not the ESP AES backend or entropy. Upstream-reported hardware success is not a SKAC result. No reference tests were copied or executed. M3 must establish independent primitives, direction/session semantics, nonce/key lifecycle and an acceptable security basis; otherwise production access-control release is blocked.
