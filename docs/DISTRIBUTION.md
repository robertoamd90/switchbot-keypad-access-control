# Private beta distribution review

This review covers the immutable [private CI candidate](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46756574432/artifacts/15546355139) from `7bc077ce4301dc1bca4e647f409809f3c28f5c83`. The [candidate notes](BETA_CANDIDATE_7BC077C.md) accompany it. The original bundle and its checksum inventory remain unchanged. Internal bench access and onward distribution are separate decisions.

## Proposed delivery

For an invited beta, offer the verified installer archive, its two chip-specific application-only OTA files, the release notes and notices through an approved private download channel. The existing CI artifact is suitable for internal acceptance and expires after seven days. For onward delivery, use a channel that keeps the matching source and notices available with the binaries for as long as needed. Verify archive access with a recipient account. The selected audience, channel and duration require maintainer approval.

The installer is a GitHub Pages site ([ADR-043](DECISIONS.md#adr-043--the-web-installer-is-a-github-pages-site-built-from-each-release)): https://robertoamd90.github.io/switchbot-keypad-access-control/. Publishing a release rebuilds it from that release's ten images. The browser loads ESP Web Tools from its pinned HTTPS CDN entry point. Desktop Chrome or Edge with Web Serial is required for fresh USB installation. OTA is a separate download followed by upload to the controller's local web page. See the [installation and recovery guide](BETA_QUICKSTART.md). Serving a bundle on localhost remains a development check only.

## Corresponding source and notices

Use the GPLv3 §6(d) network distribution route for an approved download. Give recipients equivalent source access alongside the object code at no further charge. Keep a clear link between the exact artifacts and their source. A source location on another server requires clear directions beside the binaries and continued equivalent availability. Recipients retain their GPL rights after delivery through a private channel. The GPL installation-information requirement also needs review if a User Product is transferred as part of the distribution. Supply the actual layout, build and installation instructions for modified firmware. [GNU GPLv3 §§1, 4–6 and 10](https://www.gnu.org/licenses/gpl-3.0.en.html)

Prepare a companion source and notice download for that binary set:

1. Archive the complete SKAC tree at the candidate SHA, including the BBB adaptations and notices, CMake files, target defaults, dependency locks, partition CSV, site sources, and scripts to generate embedded assets, build, package and verify. Keep the candidate's metadata and full hashes with it. A moving branch link or bare source commit label is insufficient.
2. Resolve and retain the exact SDK checkout and relevant recursive source submodules, the two managed package archives and their notices, and the inputs and scripts for the generated certificates and embedded UI. Record the pinned compiler/toolchain recipe and where the toolchain and its notices can be obtained. See the [firmware inventory](FIRMWARE_NOTICES.md) and [upstream license texts](distribution/licenses/README.md).
3. Keep the installer license/provenance record alongside the files. If the CDN component or generated dependencies are copied or mirrored, include their applicable license and copyright notices with the copies and retain the exact package/source inputs. See the [installer inventory](INSTALLER_NOTICES.md).
4. Verify the source bundle on a clean machine by following [the pinned build and verification procedure](DEVELOPMENT.md#private-beta-candidate). Confirm the same layout, target, version and dependency pins. Build timestamps and ELF digests can differ on a rebuild. A recipient verifies a delivered image against the hashes from its original build. To inspect the historical bundle with the verifier, use a checkout or detached worktree at the exact candidate SHA.

Start the SKAC source portion with `git archive --format=tar.gz --prefix=skac-7bc077c/ --output=skac-7bc077c-source.tar.gz 7bc077ce4301dc1bca4e647f409809f3c28f5c83`. This captures tracked SKAC sources. Add the separate pinned external inputs and the companion review materials before offering the source download.

All third-party grants remain with their respective material. The [project license policy](../LICENSE_POLICY.md) and [notices](../THIRD_PARTY_NOTICES.md) cover the independent SKAC implementation and individually audited reuse.

## Licensing review status

[ADR-035](DECISIONS.md#adr-035--retain-gpl-30-only-and-close-the-vendor-licensing-investigation) closes the current investigation. The maintainer owns SKAC and BBB and retains GPL-3.0-only for SKAC. The verified third-party licenses, notices and attribution remain in force. The earlier analysis of a possible linking exception is preserved in the [historical review](https://github.com/robertoamd90/switchbot-keypad-access-control/blob/bca0220c8fb3dde9276b79082eb1445fdbdd5dc4/docs/DISTRIBUTION.md#narrow-linking-permission). No exception was adopted.

The exact Xtensa flash archive terms, the applicable net80211 BSD notice and the GPLv3 Corresponding Source treatment of the precompiled vendor libraries remain deferred distribution-review items. Legal compliance for distribution remains unconfirmed. Development and private validation continue. Reopen the investigation only on concrete new evidence or explicit maintainer request. [Firmware evidence](FIRMWARE_NOTICES.md)

## Remaining release gates

| Gate | Required evidence or decision |
| --- | --- |
| Deferred vendor licensing review | Retain the verified radio object-form grants and existing notices. Carry the remaining Xtensa, net80211 and Corresponding Source questions into any proposed binary distribution decision. [Review status](#licensing-review-status) |
| Verify the final notice and source payload | Retain application and bootloader link evidence for the next exact distribution build and check shipped notices against it. Assemble the companion payload with the exact source inputs and confirm recipients can fetch and build from it. The existing CI bundle has source IDs and a scoped notices file. Keep the companion review with it. |
| Hardware acceptance | Complete and record the [isolated acceptance matrix](ROADMAP.md#3-accept-that-same-candidate-on-isolated-hardware) for the exact artifact offered. Use only claims supported by the resulting evidence. |
| Private reporting and approval | Confirm a direct private reporting route with the maintainer during recipient onboarding. Verify download/source access and record approval of the artifact, audience, channel and support limits. [Reporting procedure](SECURITY.md#private-vulnerability-reporting) |

Conveyance or deployment requires resolution of the applicable gates and maintainer authorization.
