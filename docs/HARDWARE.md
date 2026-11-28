# Universal hardware configuration

Accepted: chip-specific, board-agnostic, runtime-configurable. Initial validation proposals are ESP32 and ESP32-C3. ESP32-S3/C6 are future candidates, not supported devices. The prototype has booted on the authorized ESP32-C3 SuperMini; physical relay safety and ESP32 hardware remain unvalidated. The pure validator and native capability adapter are now implemented; see IMPLEMENTATION_STATUS.md for results. ESP32-S2 is not a BLE keypad candidate because it lacks integrated Bluetooth; any additional SoC requires verified BLE, memory and IDF dependency review.

## Firmware and templates

Firmware identity is `(SoC, flash minimum, partition-layout ID, security/memory profile)`; board LED/relay pin differences never justify separate binaries. The current prototype uses the verified `4m-dev-v2` dual-slot layout and requires at least 4 MB flash. Full-capacity memory and power-interruption validation remain pending. C3 single-core behavior is a mandatory scheduling test case.

Implemented board template schema 2 is `{schema:2,target:"esp32"|"esp32c3",name:"Board label",gpio:[...],reserved_gpio:[...]}`. `gpio` lists pins exposed by the actual board; `reserved_gpio` further excludes pins used by its wiring/peripherals. Neither array overrides chip memory/strap/debug/console or output-capability restrictions. The template contains no outputs, action types, pulse durations, credentials or MQTT settings. This corrects the earlier relay-profile template (superseded by ADR-028); it is not a Tasmota-format compatibility claim.

Hardware → Board template provides editable/copyable JSON text and explicit Apply. Hardware → Relay outputs separately maps logical output names to declared eligible GPIO and polarity/operating settings. Actions chooses a named logical output; it cannot select or declare GPIO. An unconfigured generic device exposes no relay GPIO choices. Optional LED/button roles and community board catalog remain future extensions, with module-specific evidence required. No board pin list is compiled into the application. Community templates are untrusted data and need provenance and physical validation.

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

## Implemented conservative validation policy (development)

`skac_hardware` combines SDK-provided valid/output masks with mandatory target reservations and an explicit module-declared mask. Reservations cannot be overridden by a template/caller declaration. A completely unassigned configuration is valid without a module declaration; any assigned peripheral/output requires confirmed module eligibility. Extra runtime-peripheral reservations can only remove pins. The native facade reads exposure/reservations from the runtime board template. Selecting an output pin never declares it exposed. Mandatory SoC/peripheral reservations remain enforced. Native GPIO application now exists; no pins are selected on generic first boot.

ESP32 policy reserves GPIO6–11 and 16–17 for memory, GPIO0/2/5/12/15 for strapping, GPIO12–15 for JTAG and GPIO1/3 for UART console. ESP32-C3 policy reserves GPIO11 (VDD_SPI) and 12–17 for memory, GPIO2/8/9 for straps, GPIO4–7 and 18–19 for pad/USB JTAG and GPIO20/21 for console. This intentionally conservative development policy has no expert override. GPIO existence/output capability still comes from the selected SDK, not a board whitelist. Input-only pads may be eligible for a recovery input but never an LED/relay output, subject to module/peripheral reservations. This is not a statement that all remaining pads are electrically safe on an unknown board.

Evidence: ESP-IDF v6.0.3 commit `76f5dedd9950a3012fee8fb7d5586df21fc67802`, docs/en/api-reference/peripherals/gpio/esp32.inc and esp32c3.inc; components/soc/<target>/include/soc/soc_caps.h and components/soc/<target>/register/soc/io_mux_reg.h. These SDK facts were independently summarized into policy, not derived from the unlicensed bridge. Runtime relay GPIO application and target-bound output template metadata are implemented. Optional LED/button/module metadata, dedicated recovery controls and physical boot measurements remain pending.

Persistence is access-profile schema 2, with the board description separate from logical output wiring and actions. Legacy schema 1 migrates only previously assigned GPIO into a named minimal profile; no other pins or board identity are guessed, and existing output/action/credential definitions are retained. A template excluding a currently assigned pin is rejected until the output is reassigned. A successful board change stops outputs and disables affected GPIO assignments for review.
