# Permanent agent instructions — SKAC

Read this file before modifying the project, then read CODEX_START.md and the documents relevant to the change. Documentation and source code are English. The maintainer identity is `robertoamd90`; preserve the repository-local noreply Git identity.

## Mission and accepted boundaries

Build SwitchBot Keypad Access Control (SKAC), “Your keypad. Your rules.”, as a maintainable standalone access-control appliance. Native ESP-IDF, local-first operation, initial Keypad Touch scope, local credential identification and authorization, direct GPIO relays, optional MQTT, embedded authenticated web configuration, bounded diagnostics/access history and versioned persistence are accepted requirements. ESPHome and Home Assistant are not dependencies. Home Assistant is a later optional observer.

Hardware is chip-specific, board-agnostic and runtime-configurable. Initial validation candidates are ESP32 and ESP32-C3, not claims of compatibility. No arbitrary output pins on first boot. Optional LED/button; templates are data, not firmware variants. Validate capabilities, conflicts, flash/PSRAM, straps, USB/JTAG and module reservations. Software cannot guarantee safe electrical behavior before initialization.

## Licensing and provenance

Use independent implementation with documented provenance. This is not a formally separated clean-room process. Do not copy, mechanically translate, cosmetically restructure or import unlicensed SwitchBot Keypad Bridge code, tests or assets. Reading reference code does not grant reuse rights. Fork ownership does not establish ownership of upstream or other contributors' expression. Document technical facts separately from implementation expression.

SKAC-authored material is GPL-3.0-only under LICENSE and LICENSE_POLICY.md. Selective GPL-compatible BBB reuse requires a pinned source, file/license/dependency audit, preserved notices, modification records and a PROVENANCE.md entry in the same change. Never apply SKAC's license to material with unresolved rights. Preserve the README Project Origins & Acknowledgements section verbatim unless explicitly instructed otherwise by the maintainer.

## Security invariants

Default deny. Unknown, invalid, ambiguous or unauthenticated events must never authorize physical actions. Decryption is not authenticity; GCM is not automatically replay protection. Do not bypass verification, downgrade cryptography or relax tests for interoperability. Block production access-control release if adequate protocol security cannot be demonstrated.

Never log, commit or expose passwords, tokens, keys, PIN values, sensitive credential data or confidential raw frames. Use synthetic fixtures and authorized isolated hardware. Keep real captures and secrets outside Git. Administrative changes, learning, restore, reset and OTA require authorization. Learning records a reference but grants no access. Do not inherit optional authentication, secret-export behavior or indiscriminate NVS erasure from a reference.

BLE transport, protocol/security, normalized events, policy and action providers have separate ownership. Protocol code cannot trigger relays or MQTT. MQTT/network/UI/storage failure cannot block the local decision/output path. Bound queues, buffers, retries and task work; make overload behavior explicit. Never test unvalidated firmware on production access systems.

## Engineering workflow

The maintainer has authorized autonomous incremental implementation through project completion after Phase 0. Continue implementation, meaningful tests, private commits/pushes and readiness preparation without repeatedly requesting routine milestone permission. Maintain docs/OPEN_QUESTIONS.md as the consolidated final review register. Evidence-dependent protocol/security/hardware gates remain binding: authorization does not substitute for measurements, rights or adequate cryptography. Follow docs/ROADMAP.md dependencies and document provisional decisions. Record significant changes in ADRs with context, alternatives, decision, rationale, evidence, consequences and status; do not silently revise accepted architecture. Use small reviewable commits, focused interfaces, explicit ownership and minimal dependencies. Prefer C for platform code unless a justified ADR selects otherwise; avoid unnecessary class hierarchies or a scripting language.

For each implementation change define objective, acceptance criteria, relevant tests, resource effects, build results and limitations. Test negative authorization paths and failure modes, not just successful examples. Report actual results separately from plans; compilation is not hardware validation, mocked crypto is not cryptographic verification, pairing is not security. Update affected contracts, provenance, decisions, roadmap and open questions together. Do not invent constants or results.

## Definition of done

A change meets its scoped acceptance criteria, has appropriate reproducible validation, no unexplained failures, bounded resource behavior where applicable, reviewed licensing/provenance, updated documentation and explicit unresolved limitations. Hardware claims require model/revision/wiring/firmware evidence. Security-sensitive work includes evidence that rejected input produces no physical action. Documentation-only changes need consistency/link/secret checks, not fabricated firmware builds.

## Repository and release control

Keep repository private and default branch main. No public visibility change, published release, Pages deployment, public firmware distribution or production flashing without separate maintainer authorization. Implementation commits and pushes to the private repository are authorized. This is not release permission. CI may build/test privately but must not automatically publish releases or deploy Pages.
