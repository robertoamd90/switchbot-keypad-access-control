# Third-party notices and incorporated source

## BluButtonBridge diagnostic console

Upstream: [BluButtonBridge](https://github.com/robertoamd90/blu-button-bridge/tree/bf5822b2f4822e2722da7d9a2818482e5dfdd87b), maintained by robertoamd90 and contributors.

Exact source commit: `bf5822b2f4822e2722da7d9a2818482e5dfdd87b`.

Source paths: `components/console_manager/console_manager.c` and `components/console_manager/include/console_manager.h`. SKAC destinations: `components/skac_console/skac_console.c` and `components/skac_console/include/skac_console.h`.

The upstream README licenses the project under GNU GPL version 3; its root LICENSE contains the standard GPL v3 text. These source files contain no additional per-file copyright/license notices. SKAC retains the GPL text and FSF notice in [LICENSE](LICENSE), credits the upstream component here and in the adapted source, and applies the GPL-3.0-only policy consistent with that version-3 grant. No broader ownership claim over upstream is made.

Adaptation: retain the bounded RAM ring/cursor algorithm; remove global vprintf capture, formatting and partial-line parsing; accept only audited fixed diagnostic codes; add monotonic metadata, uint64 sequence/saturation handling, bounded read batches, future-cursor gap recovery and host pthread locking. Native locking continues using FreeRTOS critical sections. SKAC tests are independently authored and are not imported upstream tests. No unlicensed SwitchBot bridge material is included.

Reviewed direct dependencies: C standard library, ESP-IDF/FreeRTOS APIs for native builds and system pthread APIs for host tests. No vendored library, web asset, font or managed package is included in this adaptation. External SDK/library notices still need an actual-linked-image inventory before firmware distribution. This record is a scoped incorporation audit, not a legal guarantee or a blanket approval of every BBB component.

## GNU GPL license document

Root LICENSE is the unmodified GNU GPL version 3 standard text, originally obtained from BBB's LICENSE at the same pin; its permission to reproduce the license document and FSF copyright notice are retained.

## External build inputs

ESP-IDF and its exact submodules/tools are external build dependencies, pinned in config/toolchain.json. Their licenses are not replaced by SKAC's root GPL policy. No public firmware distribution is authorized; before distribution record the actual linked components, vendor libraries, notices, corresponding-source and build/install obligations. See docs/PROVENANCE.md and LICENSE_POLICY.md.

## External Mbed TLS / TF-PSA-Crypto host and native build input

Exact SDK submodule: espressif/mbedtls ce3f3485a121c100f58f36d700cb35b060f6e866, selected by ESP-IDF v6.0.3. Both its root LICENSE and tf-psa-crypto/LICENSE offer Apache-2.0 OR GPL-2.0-or-later; their per-file notices remain in the external unmodified checkout. SKAC uses the Apache-2.0 option for its dependency inventory. No third-party library source is vendored; scripts/prepare-host-crypto.py fetches/verifies a pinned build input. Linked-image notices and license/source obligations still need review before firmware distribution.

## RFC7914 public PBKDF2 vector data

components/skac_crypto/skac_crypto.c and tests/host/test_crypto.c use the first 32 bytes of the two PBKDF2-HMAC-SHA256 known-answer vectors in RFC7914 section 11. They contain no actual account credentials or protocol secrets. SKAC wrapper/test code is independently authored. The IETF vector-data notification is retained in each file, in accordance with the code-component notification mechanism in Section 6.d of the [IETF Trust legal provisions](https://trustee.ietf.org/documents/trust-legal-provisions/tlp-5/). RFC7914's original notice calls this the Simplified BSD license; the Trust's corrected document identifies the unchanged license text as Revised BSD (BSD-3-Clause). No RFC implementation/pseudocode is copied.

## BluButtonBridge V1 Wi-Fi, administration and UI

Source: robertoamd90/blu-button-bridge at `bf5822b2f4822e2722da7d9a2818482e5dfdd87b` (same verified root GPL-v3 grant as above). Adapted paths: components/wifi_manager source/header/CMake; components/auth_manager source/header/CMake; selected HTTP helpers/route structure from components/web_manager/web_manager.c; CSS/header SVG/layout/status/navigation/theme/Wi-Fi scan/select interaction from components/web_manager/index.html; components/web_manager/wifi-handoff.html (self-contained CSS/markup/script, no external assets). Destination component names retain wifi_manager/auth_manager/web_manager. Source files at this pin contain no additional per-file copyright/license notices. Root LICENSE and this upstream attribution are preserved; no claim of sole SKAC authorship is made over those adaptations.

Modifications: remove gpio_manager/ble_access and board dependencies; BBB-style optional/default-off authentication (the initial forced setup was corrected), explicit RAM driver storage, recovery AP on reconnect, SKAC names, redacted Wi-Fi/AP/auth backups, authentication enforced only when explicitly enabled and partial auth records closed. The web adapter keeps BBB HTTP helpers/Basic authentication and uses a small optional-auth/status/Wi-Fi route subset plus new SKAC markup/script, omitting BBB button/MQTT/OTA/device routes. The handoff page retains its BBB layout/polling flow with SKAC names, current status field and same-origin JSON completion request. It bounds requests/JSON depth, checks write content-type/origin and clears request credential copies. Existing custom SKAC auth/owner/worker gates are not required by this V1 composition. Ordinary NVS/HTTP risks and the shared factory AP default remain explicit; this is not advanced transport/physical security.

Direct dependencies: official ESP-IDF Wi-Fi/event/netif/NVS/HTTP/system APIs, FreeRTOS, lwIP/C library, existing SDK Mbed TLS and managed espressif/cjson. No BBB BLE code, board profiles, fonts, images, external web libraries or unlicensed SwitchBot bridge material imported. Scope covers these files only; actual linked SDK notices/corresponding-source obligations remain required before distribution.

## External cJSON input

Registry dependency espressif/cjson `1.7.19~2`, component hash `e788323270d90738662d66fffa910bfe1fba019bba087f01557e70c40485b469`; package metadata identifies idf-extra-components commit `1387cec28a9b40654be7892114bd7d26fcd3869c`, path cjson. License: MIT, Copyright (c) 2009-2017 Dave Gamble and cJSON contributors, verified from the downloaded package LICENSE and [official registry license](https://components.espressif.com/components/espressif/cjson/versions/1.7.19~2/license). Native target lockfiles and host file SHA256 checks retain exact input identity. Source/LICENSE remain external, not vendored; preserve the MIT notice/text in any future binary/source distribution. Host tests fetch the exact registry package, not an assumed identical upstream tag.


BBB UI restoration modifications: reuse its actual tab/card/status/theme and network-search interaction rather than a flat form page; replace unrelated button-device UI with independently authored guided Touch setup and named account device cards that retain secondary MAC display. Native scan export remains BBB-based; add its captive-portal redirect, redacted AP settings/runtime controls and reported credential-clear failures. No unlicensed pairing UI or additional third-party assets are imported.

## BluButtonBridge MQTT, manual OTA, SSE and installer styles

Pinned source remains `robertoamd90/blu-button-bridge@bf5822b2f4822e2722da7d9a2818482e5dfdd87b`, under its root GPL version 3 grant; reviewed source files have no additional per-file notices. Added reuse:

- `components/mqtt_manager/mqtt_manager.c`, `include/mqtt_manager.h`, `CMakeLists.txt`: retain broker lifecycle, connection/settings helpers and redacted snapshot. Exclude backup/secret-export paths and the duplicate BBB-only MQTT action table because SKAC needs one shared GPIO/MQTT action catalog. Propagate settings errors, persist disable state, zero temporary password buffers, bound outbox to 8192 bytes, use enqueue publishing, and verify optional TLS server certificates/hostnames through the IDF trust bundle. The independent local executor uses a separate fixed publish queue, never broker I/O.
- `components/ota_manager/ota_manager.c` manual upload session structure and `ota_manager_upload_begin/write/finish/abort` (upstream lines 56–59 and 225–271), and corresponding header declarations: reuse the inactive-slot streaming/validation/boot-selection operations. SKAC independently adds HTTP upload bounds, same-origin/admin checks, chip/project/layout checks and explicit inactive-output maintenance. Deferred upstream staged GitHub/download jobs are not imported into this manual path.
- `components/web_manager/web_manager.c` `send_sse_event`, console generation/async-task/request handling (upstream lines 467–599): retain async SSE transport. Adapt to the already audited SKAC fixed-code ring, uint64 cursors, boot identity, 30-second connection lifetimes, one active viewer and authentication-change invalidation. No global printf interception or confidential protocol material is streamed.
- `site/styles.css`: retain BBB installer styling; no external fonts/assets are copied. SKAC installer markup, multi-chip packaging and controller-runtime template workflow are independently authored from the documented manifest interface.

Direct new managed dependency: Espressif `mqtt` 1.0.0, component hash `ffdad5659706b4dc14bc63f8eb73ef765efa015bf7e9adf71c813d52a2dc9342`, same version selected by the pinned BBB lock; its downloaded root LICENSE is Apache-2.0 and source notices remain in the external managed component. The exact target locks are retained. IDF app_update, GPIO, timers, NVS, HTTP, FreeRTOS, Mbed TLS and the SDK certificate bundle remain external SDK inputs under their own notices.

The private browser installer references ESP Web Tools **10.5.2** (resolved from BBB's v10 dependency, then pinned), whose package declares Apache-2.0. It is loaded from the CDN, not vendored or relicensed; internet access is required for this component. Its [official documentation](https://esphome.github.io/esp-web-tools/) specifies automatic manifest chip selection, secure-context requirements and optional erase prompts. Generated bootloader headers are checked against the exact DIO/4MB/frequency profile before packaging separate parts. No public installer, release or redistribution has been deployed; the complete linked/browser transitive notice inventory remains a distribution prerequisite.
