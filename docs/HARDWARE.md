# Universal hardware configuration

Accepted: chip-specific, board-agnostic, runtime-configurable. Initial validation proposals are ESP32 and ESP32-C3. ESP32-S3/C6 are future candidates, not supported devices. No SKAC hardware has been tested. ESP32-S2 is not a BLE keypad candidate because it lacks integrated Bluetooth; any additional SoC requires verified BLE, memory and IDF dependency review.

## Firmware and templates

Firmware identity is `(SoC, flash minimum, partition-layout ID, security/memory profile)`; board LED/relay pin differences never justify separate binaries. A 4 MB dual-slot profile is a hypothesis inherited from BBB packaging constraints, not yet an accepted SKAC minimum. Measure firmware, TLS/BLE heaps, config and history needs before selecting layouts. C3 single-core behavior is a mandatory scheduling test case.

Proposed versioned template data: schema_version, template_id/revision, declared target/module constraints, optional LED GPIO/polarity, optional recovery button GPIO/polarity, named outputs with GPIO/polarity/mode/pulse duration/inactive startup policy, reservation declarations and explanatory wiring notes. GPIOs are nullable for absent peripherals. Schema limits and exact representation are provisional. Import/export/edit uses ordinary validated configuration; no template executes code. Community templates need source/license, known module revision and validation evidence; treat all as untrusted input.

Generic first boot assigns no LED/button/relay. Administrator explicitly configures and validates hardware before enabling output rules. A connected web client is not needed afterward. Template loading never activates outputs or silently changes target.

## Capability policy

Hardware Manager owns reservations and validation, action executor owns operational output state. Validation must combine IDF SoC capability data with explicit module/board constraints; a numeric GPIO existing is insufficient.

1. Verify schema, detected SoC/layout and known module requirements. Unknown reserved wiring stays unsafe pending declaration.
2. Check output-capable versus input-only pins, digital availability, duplicate assignments, LED/button/relay conflicts and peripherals already in use.
3. Reserve flash/PSRAM and module-internal pins, including memory variants that cannot be inferred from a generic SoC name.
4. Account for strap levels and ROM/boot behavior; default-deny unsafe or uncertain pin uses. Any expert override needs a reviewed policy, never a generic bypass.
5. Account for USB/USB-Serial-JTAG, JTAG, console and recovery paths; do not disable the only recovery mechanism by a template change.
6. Verify polarity, safe inactive level, pulse bounds, mode and conflicting rules. Stage configuration and require explicit application; boot/update/restore repeat validation.

Use official target/module datasheets and selected IDF GPIO capability definitions when implementing the tables; no unverified exhaustive pin list is provided here. Additional board wiring, attached loads, external pull-ups, level shifters and relay transistor behavior cannot be auto-detected. The admin must declare these constraints. Do not present the UI's capability check as an electrical safety certification.

## Relay safety and recovery

Keep arbitrary pins untouched on first boot. For explicitly configured safe pins, prepare the inactive output latch before enabling output drive, following target-specific APIs and measurement. External bias/driver circuitry must hold a non-activating relay state during power ramp, reset, ROM and bootloader; firmware cannot eliminate every glitch. Assess active-low boards, brownouts, reboot, OTA and cable reconnect with a scope/logic analyzer and isolated load. The appropriate fail-safe/fail-secure mechanical design is a deployment decision, not inferred from logical GPIO polarity.

Proposed recovery: reject invalid snapshot, keep outputs disabled, expose only protected recovery/serial diagnostics, restore a known compatible snapshot if safe, otherwise serial reflash. Recovery AP must not become an unauthenticated takeover path. Factory reset removes association, secrets, credential mappings, rules and hardware assignments; no default output appears. Optional hardware button must be configured and electrically safe, never assumed to be a board's BOOT pin.

## Required validation record

Record SoC/revision, module, flash/PSRAM, board wiring, relay/power circuit, target/layout, firmware SHA, template/schema revision, measured startup/reset waveforms and all power/network failure results. Compilation alone never marks a board supported. Runtime templates need schema migration and compatibility tests across OTA.
