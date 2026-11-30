# Temporary NFC occupancy interoperability bench

Branch: `exp/nfc-occupancy-bench`, based on `feat/touch-beta` commit `42b8992`.
Scope: owner-authorized, isolated SwitchBot Keypad Touch and classic ESP32 Relay AC X2. This experiment is not merged into the development branch. The maintainer subsequently explicitly authorized the experimental OTA installation; the installation evidence is recorded below.

## Research question and source facts

Does the physical Touch accept read-only NFC occupancy requests using this controller's existing shared key in slot `0x88`? The answer remains **INCONCLUSIVE: the tested central session-opening path returns a four-byte status-2 error before any NFC occupancy request**. No maintenance request, reassociation, credential modification or action was initiated by the agent while preparing/installing this image.

The [pinned opensb reference](https://github.com/MyrikLD/opensb/tree/82febe1d71b8aaf646337a823bc46e7c07b6a7c0) describes an NFC existence request and a software sweep of slots 0–99. This is a library range, not verified physical capacity. See [KEYPAD_MAINTENANCE.md](KEYPAD_MAINTENANCE.md) for paths, license and limitations. Its decryption path omits reply-tag verification; this experiment retains SKAC's native verification and does not copy that behavior or upstream implementation/tests.

The logical body is the existing read group/NFC category/existence subcommand plus slot. Only session opening and that request are reachable from the scan. Packet/card-data retrieval and PIN/NFC mutation codecs are not invoked. No new account authentication, administrative key or provisioning is used.

## Running the test after installation approval

Open the already-paired keypad's dedicated page. Below credential mappings, **Scan NFC slots** automatically selects its address and current pairing generation. Wake the Touch and keep it nearby; do not present credentials during the scan. Only one controller should actively communicate with the shared lab Touch at a time.

The firmware refuses stale/unknown devices, active BLE/setup/OTA work and active or uncertain outputs. It temporarily pauses action admission without changing GPIO levels or saving settings. Manual actions and configuration writes are refused during the test. BLE runtime advertising is restored after the central operation ends; action processing resumes with its prior armed state. Queued pre-test access/MQTT work is discarded rather than replayed. Pairings, Wi-Fi and credential mappings are preserved.

Each slot uses a fresh native GCM session followed by one occupancy request, sequentially. This avoids assuming how this firmware advances a nonce across independent requests. There is no retry under another key, mode fallback or continuation after explicit rejection. Every counted reply, including zero-ciphertext replies, must pass the existing 16-bit GCM tag-prefix check. Plaintext is wiped and never exported. The clear status byte is outside the protocol's empty AAD and is **not authenticated by that check**.

Requests await bounded BLE operations; the scan loop has a 180-second budget, plus an in-flight operation and cleanup. An absent response, disconnect, unsupported mode, malformed or ambiguous reply stops the sweep and cannot establish an authorization denial. Unexpected notifications stop attribution rather than being treated as another slot's reply. Cleanup closes/cancels the central connection, invalidates callbacks, wipes temporary protocol material and releases the worker. The two shared central-transport semaphores are reused with provisioning and remain allocated; no per-slot task or heap allocation is introduced.

## Interpreting the panel

- **PASS:** the complete 100-slot sweep returned understood, tag-verified replies and at least one occupied slot was reported. This is interoperability evidence under the reference's status interpretation, not a guarantee of status authenticity or write permission.
- **FAIL:** an explicit device rejection or local GCM verification/construction failure stopped the test. The error distinguishes these causes. A bad tag is not proof of an authorization rejection. Session rejection status is unauthenticated.
- **INCONCLUSIVE:** transport timeout, unsupported or unexpected response, ambiguity, incomplete scan or unconfirmed cleanup. An all-status-`2` sweep is inconclusive: the reference treats bare status `2` as empty but its generic enum also calls it ERROR.

The empty count is the number of tag-verified **candidate empty** replies under that reference convention; occupied IDs are slot indices, never card contents or a claim that they equal runtime credential references. Status `2` with an unexpected payload is not treated as empty. Partial results stay visible and the progress count includes replies examined before stopping.

The panel shows current BLE connection and negotiated-session state, verified reply/failure counts, last clear device status, errors, elapsed time, free 8-bit heap and largest free block. Minimum free heap is the controller's boot-lifetime low-water mark. Scan minimum is the lowest free heap sampled at progress/cleanup callbacks, not continuous heap tracing. Current free/largest values are sampled when the result is read; cleanup resources may already have been reclaimed. Results are bounded RAM state for the selected device/generation, disappear on reboot, and are cleared on local removal. No secrets, confidential frames or decrypted card bytes are logged or stored.

## Preparation evidence

ESP-IDF 6.0.3 built ESP32 and ESP32-C3 for the existing `4m-dev-v2` layout. Both isolated build source snapshots were compared byte-for-byte with the final application checkout. The ESP32 application is 1,347,360 bytes; C3 compilation regression is 1,432,224 bytes. All 63 host regressions pass under the configured ASan/UBSan host build, including the focused crypto/codec/HTTP and native-callback cases. The synthetic NFC browser test and the existing embedded UI lifecycle pass in isolated headless Chrome; neither contacts hardware. Native callback tests exercise late-connect cleanup, pending-handle ownership, bounded mailbox behavior, duplicate/oversized notifications and cleanup wiping.

ESP32 application SHA-256: `68811d1312c21200b566250234276bca3792dcb491b06acc7c58dc754441dcb0`.
ESP32 app ELF SHA-256: `37052b2fca9f2ff0dd1dd708993fbe0fa6a19497e6ca45df6a33c324cdb8d77d`.
C3 app ELF SHA-256: `7922b5a8903c10d303f04404f35470db99f26efa3db91d54295600a70925a84c`.

Local application-only artifact: `build/nfc-bench/skac-nfc-occupancy-esp32.bin` (ignored build output). The corresponding local `ota-evidence.json` contains only system/build identity and preservation comparisons, not board backups, credential contents or keys.

## Actual hardware evidence

After the maintainer explicitly requested installation, application-only OTA on the classic ESP32 Relay AC X2 succeeded. The device reported the expected app ELF digest above, validated OTA state `2`, unchanged `4m-dev-v2` layout and running application offset `0x210000` (previously `0x40000`). Hash comparisons of access configuration, Wi-Fi, AP, optional authentication and MQTT views matched across the restart; associated keypad address/name/generation matched as well. No settings content or pairing key was exported to the evidence record. The C3 was not flashed.

**No occupancy experiment was initiated by the agent.** Device acceptance, rejection and slot contents remain unknown at the post-install verification checkpoint. The UI is ready for the maintainer's manual Scan NFC slots request. Successful native runtime events from earlier work and a successful OTA do not establish maintenance permission. A successful read would not establish write permission. No unexpected security weakness is claimed; any confirmed finding is intended for private reporting to SwitchBot.

## First maintainer-run attempt

The maintainer supplied the panel result after running the installed ESP32 experiment. This is user-reported hardware evidence, not an agent-observed BLE capture:

| Observation | Reported value |
| --- | --- |
| Final result / elapsed time | INCONCLUSIVE / 5,679 ms |
| Last clear response status | 2 |
| Slots checked | 0 / 100 |
| Verified replies / verification failures | 0 / 0 |
| Occupied slots / candidate empty count | None reported / 0 |
| Connection / GCM session at completion | Disconnected / Closed |
| Free heap / largest free block | 41,756 / 31,744 bytes |
| Boot minimum / minimum sampled during scan | 21,188 / 36,716 bytes |
| Error | Malformed or ambiguous GCM session response for slot 0 |

The source calls the occupancy encoder/write only after `scan_open_session` succeeds. This specific failure therefore occurs before slot 0's occupancy request, not in its reply parser. In this image, the handshake parser checks for exactly 20 response bytes before inspecting status/mode. The reported error with outer status 2 consequently implies a response of a different length; its exact length and other framing metadata were not retained. That deduction is from code and panel behavior, not a captured frame.

Status 2 here is a session-opening response, so it must not be counted as an empty NFC slot. A short generic error reply is a plausible explanation, but its actual framing and cause are unknown. The result establishes neither acceptance nor an authorization rejection of NFC occupancy under key 0x88. No GCM occupancy verification was attempted, and zero failures does not mean successful authentication. Closed/disconnected are final cleanup states, not evidence that a session had previously opened successfully.

No retry, alternative key, reassociation, card-data retrieval or mutation was initiated by the agent after this report. Any further diagnostic revision should retain only nonsecret response length/stage/status/mode metadata and keep the same stop/verification boundary; raw frames or nonces are unnecessary. The research question remains open.

## Installation and rollback

For subsequent installations use the existing application-only OTA path after explicit maintainer approval, checking `/api/system` chip/layout/build identity before upload. OTA selects the inactive application partition and preserves settings; do not erase NVS or install a full-flash bundle. Before any later USB maintenance, read `running_offset` again because OTA changes the running slot. Keep the prior normal image available for an approved OTA return. Do not merge or publish this branch, and do not activate real access actions as part of development validation.

## Diagnostic framing revision

A follow-up on the same temporary branch retains the session reply length and clear status, plus mode only when the response has the successful fixed-size handshake shape. These are nonsecret framing fields; no frame, nonce, key or decrypted payload is retained. The panel exposes these separately from GCM verification and occupancy. Unexpected opening replies explicitly say that the NFC query for that slot was not sent. The request bytes, key selection, strict parser, rejection stop and supported GCM verification are unchanged; no automatic retry or scan is introduced.

Focused Touch/HTTP/native-callback/NFC host regressions (4/4), the expanded synthetic browser regression and both ESP32/C3 builds pass. Authored short-error tests cover lengths 1–4 without releasing a nonce; the browser test reproduces a hypothetical one-byte status-2 opening error without claiming that was the actual hardware frame length. The complete 63-test suite's earlier result remains scoped to the original experimental image.

Revision ESP32 application: 1,347,728 bytes, SHA-256 `b17a2257271d4a21f75e73e4680eb5e8ade4c61083e49c761de7be8ed1fbb472`, ELF SHA-256 `b926816988742083aae5d725813be91cea67cd66953b63edeff49df68d4ec426`. Local artifact: `build/nfc-bench/skac-nfc-occupancy-metadata-esp32.bin`. Application-only OTA on the same authorized Relay AC X2 is verified: expected ELF digest, validated OTA state `2`, active slot `0x40000` (previously `0x210000`), matching settings-view hashes and matching associated keypad identity/generation. The C3 was not flashed. No scan was initiated by the agent. The subsequent maintainer-run attempts and their framing metadata are recorded below.

## Second maintainer-run attempt: BLE connection failure

On the diagnostic framing revision, the maintainer reported INCONCLUSIVE after 4,243 ms with `Could not connect to the associated keypad; response was not an authorization decision`. Session reply length/status were absent and mode unavailable. Slots checked, verified replies, verification failures and candidate empty count were all zero; no occupied slots were reported. Final connection/session state was Disconnected/Closed. Free heap was 41,216 bytes, largest block 36,864 bytes, boot minimum 19,008 bytes and minimum sampled during scan 26,744 bytes.

This is user-reported panel evidence. Inspection of the matching code places this error at the central connection step, before service discovery, session opening or occupancy writes. It therefore adds no evidence about acceptance/rejection of maintenance requests or shared-key permissions. The panel does not distinguish immediate NimBLE initiation failure, connection completion error and wait expiration, so the exact connection failure cause is unknown; 4,243 ms alone does not establish a timeout, sleeping device, competing controller or memory fault. The earlier status-2 session reply belongs to a separate attempt and must not be carried over into this one.

No additional command, firmware change or automatic retry was initiated by the agent in response. A controlled manual retry should first ensure the nearby keypad is awake and another client is not occupying its BLE connection; those are checks, not established causes. Repeated connection failure should end retries pending concrete connection-error evidence, rather than changing keys, reassociating or relaxing verification.

## Third maintainer-run attempt: four-byte session error

The maintainer reported a session response of **4 bytes, clear status 2**, with no reported session mode. The panel ended INCONCLUSIVE after 2,506 ms with `Unexpected session reply: 4 bytes, status 2; NFC query not sent for slot 0`. Slots checked, verified replies, verification failures and candidate empty count were all zero; occupied slots were not reported. Final connection/session state was Disconnected/Closed. Free heap was 41,220 bytes, largest block 34,816 bytes, boot minimum 19,008 bytes and minimum sampled during scan 36,600 bytes. These are user-reported physical observations, not a raw capture.

Unlike the second attempt, the central path reached the session-opening exchange and received a response. The request specifies key slot `0x88` but does not itself authenticate possession of its key; a successful handshake would be followed by the encrypted occupancy request. The four-byte status-2 reply is an error response at that earlier stage. Its status is unverified and gives no specific reason: it does not establish a wrong key, an NFC permission decision or the behavior of another untested supported workflow. The strict parser requires the successful 20-byte session shape before using any nonce, hence the displayed INCONCLUSIVE rather than a verified session or a tag failure.

**Stop this bench sequence here.** No NFC occupancy request was sent in any reported attempt, so read support and slot contents remain unresolved. The tested session-opening route did not succeed under the existing slot selection. Respect the error; do not retry automatically, change keys, reassociate, introduce cloud/admin keys, relax verification or send commands without a successfully established supported session. No write permission or security weakness is established. The scan ended with Disconnected/Closed, but a fresh physical normal-operation/actuation test was not performed by the agent. No further hardware commands or firmware changes were initiated in response to this report.
