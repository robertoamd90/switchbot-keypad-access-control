# Runtime board configuration

ADR-032 is the current physical authority and supersedes conflicting output ownership in ADR-028/031. ADR-031's GPIO capability and active-ownership checks remain. This document records accepted behavior; implementation evidence and limitations are in [IMPLEMENTATION_STATUS.md](IMPLEMENTATION_STATUS.md). No new validation is claimed here.

Firmware remains chip-specific and board-agnostic: one source tree and binaries by SoC/layout, with board wiring stored as runtime data. ESP32/C3 are initial validation targets, not certified support. No board-specific firmware or guessed first-boot output is used.

## Board template and outputs (ADR-033)

Board template = how the board is built. System → Hardware edits it as schema-4 JSON: board `name`, `target`, exposed `gpio`, `reserved_gpio` and optional integrated `led` and `button` roles with polarity. It is the only editor of board properties and contains no outputs, relays, wiring, actions, rules, modes or pulse durations, so one board model has one template whatever is connected. Apply validates the whole candidate and revision before changing hardware.

Outputs = what is connected. The Outputs page lists each installation output `{name,gpio,active_low,enabled}` with logical ON/OFF and commanded HIGH/LOW, and provides graphical create, edit, disable and delete. GPIO choices come from the template, real SoC capability and existing assignments. Outputs have no mode or pulse duration; live state is commanded, not physical relay feedback.

The supplied [generic SuperMini template](../hardware/templates/esp32c3-supermini.json) declares board exposure and LED8/button9 active-low, with no outputs. Exposed pins are candidates only; this template makes no relay-pin selection. Match the actual board variant and wiring before adding outputs on the Outputs page. Never apply a catalog template or enable newly described roles/outputs automatically on an existing controller.

Legacy profile JSON schema 1–3 outputs restore as installation outputs, separate from the board template. SKAP v1 migration carries compatible physical outputs over and moves legacy pulse durations into their corresponding actions. New compact access backups use SKAP v2; hardware configuration uses SKCF v2; history writes SKAH v3 and reads v1/v2. Preserve assignments, output identities and pairing when valid. Reject incompatible or ambiguous mappings without guessing GPIOs or wiping unrelated settings.

## Capability and ownership checks

The template is the board exposure/reservation/role/output authority. Do not duplicate it with a hardcoded board GPIO blacklist. Native validation must:

1. Check schema, target, real SDK digital input/output capabilities, duplicate pins and role/output conflicts.
2. Exclude actual flash/PSRAM use and active driver/console ownership, including `esp_gpio_is_reserved`.
3. Enforce declared exposure and `reserved_gpio`; a valid chip pin alone does not establish board exposure.
4. Show declared but unavailable pin choices with concrete reasons, such as capability, reservation, role/output conflict, memory use or active peripheral ownership.
5. Validate before Apply and repeat validation at boot/restore. Make affected old outputs inactive using the old map before changing ownership, then initialize changed/new outputs inactive using the new map. Unaffected outputs keep their commanded state and pulse deadline across unrelated edits.

Strapping, pad-JTAG and UART labels alone are not blanket exclusions. They can require electrical care but do not override actual ownership checks. The C3 target uses its native USB console: GPIO18/19 are protected and UART20/21 remain available when otherwise unowned. ROM and an older bootloader can still affect pads before application startup; firmware does not remove that electrical limitation.

## Actions and live status

Actions refer to a named physical output, never a GPIO number. ON, OFF and TOGGLE cancel an older pulse timer even if the commanded level stays the same. PULSE sets the output ON and restarts its deadline using that action's duration (1–60000 ms). Ordered actions targeting the same output are valid; the last command determines the resulting state. Disabled actions/outputs and a latched executor fault cannot actuate hardware.

Manual Test executes a saved action ID through the existing executor with the current configuration revision and explicit confirmation. It never executes an unsaved draft. History marks the event `manual_test`. Development and automated tests must not activate real access hardware.

Live output status is derived from executor state: commanded HIGH/LOW, remaining pulse time, disabled state and fault state. It does not sense a relay contact or prove door operation. Driver success is acceptance of a GPIO command only.

## Electrical behavior and recovery

For configured outputs/LEDs, latch inactive before enabling output drive. External bias/driver circuitry must prevent unintended activation during power ramp, ROM, bootloader, reset and brownout; firmware cannot guarantee electrical behavior before it starts. Validate actual wiring, polarity and startup waveforms with an isolated load before any access deployment.

The optional recovery button retains its stable-release, 50-ms debounce and three-second hold behavior, with one AP request per press. Recovery preserves Wi-Fi, authentication, pairing and local actions and never bypasses login or factory-resets the device. Classic ESP32 input-only GPIO34–39 require external bias.
