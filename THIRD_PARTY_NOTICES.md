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
