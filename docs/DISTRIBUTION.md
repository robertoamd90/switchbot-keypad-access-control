# Private beta distribution review

This review covers the immutable [private CI candidate](https://github.com/robertoamd90/switchbot-keypad-access-control/actions/runs/46756574432/artifacts/15546355139) from `7bc077ce4301dc1bca4e647f409809f3c28f5c83`. The [candidate notes](BETA_CANDIDATE_7BC077C.md) accompany it. The original bundle and its checksum inventory remain unchanged. Internal bench access and onward distribution are separate decisions.

## Proposed delivery

For an invited beta, offer the verified installer archive, its two chip-specific application-only OTA files, the release notes and notices through an approved private download channel. The existing CI artifact is suitable for internal acceptance and expires after seven days. For onward delivery, use a channel that keeps the matching source and notices available with the binaries for as long as needed. Verify archive access with a recipient account. The selected audience, channel and duration require maintainer approval.

Serve the extracted installer on localhost for private testing. The browser loads ESP Web Tools from its pinned HTTPS CDN entry point. Desktop Chrome or Edge with Web Serial is required for fresh USB installation. OTA is a separate download followed by upload to the controller's local web page. See the [installation and recovery guide](BETA_QUICKSTART.md). No public hosting has been selected or exercised.

## Corresponding source and notices

Use the GPLv3 §6(d) network distribution route for an approved download. Give recipients equivalent source access alongside the object code at no further charge. Keep a clear link between the exact artifacts and their source. A source location on another server requires clear directions beside the binaries and continued equivalent availability. Recipients retain their GPL rights after delivery through a private channel. The GPL installation-information requirement also needs review if a User Product is transferred as part of the distribution. Supply the actual layout, build and installation instructions for modified firmware. [GNU GPLv3 §§1, 4–6 and 10](https://www.gnu.org/licenses/gpl-3.0.en.html)

Prepare a companion source and notice download for that binary set:

1. Archive the complete SKAC tree at the candidate SHA, including the BBB adaptations and notices, CMake files, target defaults, dependency locks, partition CSV, site sources, and scripts to generate embedded assets, build, package and verify. Keep the candidate's metadata and full hashes with it. A moving branch link or bare source commit label is insufficient.
2. Resolve and retain the exact SDK checkout and relevant recursive source submodules, the two managed package archives and their notices, and the inputs and scripts for the generated certificates and embedded UI. Record the pinned compiler/toolchain recipe and where the toolchain and its notices can be obtained. See the [firmware inventory](FIRMWARE_NOTICES.md) and [upstream license texts](distribution/licenses/README.md).
3. Keep the installer license/provenance record alongside the files. If the CDN component or generated dependencies are copied or mirrored, include their applicable license and copyright notices with the copies and retain the exact package/source inputs. See the [installer inventory](INSTALLER_NOTICES.md).
4. Verify the source bundle on a clean machine by following [the pinned build and verification procedure](DEVELOPMENT.md#private-beta-candidate). Confirm the same layout, target, version and dependency pins. Build timestamps and ELF digests can differ on a rebuild. A recipient verifies a delivered image against the hashes from its original build. To inspect the historical bundle with the verifier, use a checkout or detached worktree at the exact candidate SHA.

Start the SKAC source portion with `git archive --format=tar.gz --prefix=skac-7bc077c/ --output=skac-7bc077c-source.tar.gz 7bc077ce4301dc1bca4e647f409809f3c28f5c83`. This captures tracked SKAC sources. Add the separate pinned external inputs and the companion review materials before offering the source download.

All third-party grants remain with their respective material. The [project license policy](../LICENSE_POLICY.md) and [notices](../THIRD_PARTY_NOTICES.md) cover the independent SKAC implementation and individually audited reuse.

## Narrow linking permission

The simplest route under GPL-3.0-only is to provide the preferred source for the retained vendor code if Espressif can point to it or provide it with redistribution rights. The [System Library assessment](FIRMWARE_NOTICES.md#gplv3-system-library-assessment) does not establish that route without source. For the existing closed-object firmware design, the recommended fallback is a narrowly scoped, explicitly approved GPLv3 §7 additional permission. Use it only after confirming the independent library grants and applicable notices. The policy remains GPL-3.0-only. The exception would add a permission for the specific covered combination. [GPLv3 §7](../LICENSE) · [FSF guidance on linking permissions](https://www.gnu.org/licenses/gpl-faq.html#GPLIncompatibleLibs)

- **Authority.** The maintainer confirms ownership of SKAC and BBB. SKAC's Git authorship and the pinned BBB history corroborate the provenance of the maintainer's material. The [reuse inventory](../THIRD_PARTY_NOTICES.md) identifies the affected BBB adaptations. Apply a future grant only to material whose copyright the maintainer controls. If any other linked GPL-covered material independently requires permission, obtain it from its holders or leave that material outside the proposed combination. The underlying permissive and independent runtime grants retain their terms. [Pinned BBB revision](https://github.com/robertoamd90/blu-button-bridge/tree/bf5822b2f4822e2722da7d9a2818482e5dfdd87b) · [FSF guidance](https://www.gnu.org/licenses/gpl-faq.html#GPLIncompatibleLibs)
- **Scope.** Have the approved text permit linking and conveying SKAC and covered modified versions with only the required vendor archive files for the exact chip and SDK pins, identified by path and digest against the final link results. Limit the source exception to those named objects for which preferred source is unavailable. Cover the Xtensa archive only after establishing its independent permission. Preserve Corresponding Source for SKAC, the BBB adaptations and all other required material, plus applicable install information. Preserve all vendor license, notice and attribution conditions. A SKAC exception cannot supply Espressif or Cadence rights.
- **Publication mechanics.** Obtain maintainer approval for the text and covered files, then identify the permission in the approved sources and their notices. Retain GPLv3's rules for downstream removal of additional permissions. Recheck the archive list and authority on SDK changes and when accepting new linked GPL-covered contributions. No exception is granted by this review.

If the archive grants, full source or exception authority cannot be confirmed, keep the linked candidate for maintainer-internal bench work. An approved source-only delivery can provide the GPL-covered project source and instructions to obtain the independent SDK inputs. A future ESP32-C3 binary would avoid the Xtensa-specific gate and still require resolution of the radio, notice and source gates. Invited recipients who receive copies can trigger conveyance obligations even through a private channel. [GPLv3 §§0, 2 and 6](../LICENSE)

## Remaining release gates

| Gate | Required evidence or decision |
| --- | --- |
| GPLv3 and precompiled vendor code | Radio object-form grants verified. Preserve the applicable net80211 BSD notice. Confirm independent permission for the exact ESP32 flash-linked Xtensa HAL and resolve Corresponding Source with matching source, an applicable exclusion or an approved scoped grant. [Firmware evidence](FIRMWARE_NOTICES.md) · [Scoped fallback](#narrow-linking-permission) |
| Verify the final notice and source payload | Retain application and bootloader link evidence for the next exact distribution build and check shipped notices against it. Assemble the companion payload with the exact source inputs and confirm recipients can fetch and build from it. The existing CI bundle has source IDs and a scoped notices file. Keep the companion review with it. |
| Hardware acceptance | Complete and record the [isolated acceptance matrix](ROADMAP.md#2-accept-that-same-candidate-on-isolated-hardware) for the exact artifact offered. Use only claims supported by the resulting evidence. |
| Private reporting and approval | Confirm a direct private reporting route with the maintainer during recipient onboarding. Verify download/source access and record approval of the artifact, audience, channel and support limits. [Reporting procedure](SECURITY.md#private-vulnerability-reporting) |

Conveyance or deployment requires resolution of the applicable gates and maintainer authorization.
