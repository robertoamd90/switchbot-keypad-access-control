# Runtime board configuration

ADR-031 is the accepted template/GPIO correction after checkpoint `3b99012`. It supersedes the separate LED/button setup flow and the static pin exclusions described below as history. Implementation and validation results belong in IMPLEMENTATION_STATUS.md; this documentation correction claims no new tests, builds or hardware result.

Firmware remains chip-specific and board-agnostic: one source tree, binaries by SoC and necessary memory/layout, board wiring as runtime data. ESP32/C3 are initial validation targets; additional chips need their own BLE/memory/SDK validation. The current layout is `4m-dev-v2`, requiring at least 4 MB flash. No board-pin variant or guessed first-boot profile is introduced.

## One editable board template

Hardware → Board template owns board setup through editable/copyable JSON and explicit Apply. Schema 2 contains `name`, `target`, exposed `gpio`, board `reserved_gpio`, and optional `led` / `button` roles. Each role is `{gpio,active_low}`; null or omission means unassigned. There is no separate LED/button editor, Save operation or live `op:peripherals` path. Change or remove a role by editing and applying this same template.

The template contains no outputs, rules, MQTT actions or pulse durations. Hardware separately maps named logical relay outputs to eligible GPIO/polarity/mode; Actions selects logical output names. An output request cannot declare board exposure. Generic first boot assigns no LED/button/relay, and catalog templates or newly described roles must never be enabled automatically on an existing device. Saved settings need explicit compatibility/migration handling, without erasing unrelated configuration.

The supplied [SuperMini template](../hardware/templates/esp32c3-supermini.json) declares:

```json
{
  "schema": 2,
  "target": "esp32c3",
  "name": "ESP32-C3 SuperMini",
  "gpio": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 20, 21],
  "reserved_gpio": [],
  "led": {"gpio": 8, "active_low": true},
  "button": {"gpio": 9, "active_low": true}
}
```

With these two roles and the C3 native USB console, the expected eleven relay choices are GPIO0–7,10,20,21. This is a declaration/validation expectation, not a physical relay result. Verify the actual PCB/variant and wiring before applying it. Other actual ownership or output conflicts must still be reported. Removing a role explicitly makes its exposed pad a relay candidate when otherwise available; changing a role does not define an access action.

## Capability and ownership checks

The template is the board exposure/reservation/role authority. Do not duplicate it with a hardcoded second board GPIO blacklist. Native validation must:

1. Check schema/target, real SDK digital input/output capabilities, duplicate roles and relay/role conflicts. An input-only pad may serve a button, never an LED or relay output.
2. Exclude actual flash/PSRAM use and active driver/console ownership, using the selected target's SDK/configuration and ownership information including `esp_gpio_is_reserved`.
3. Enforce the template's declared exposure and `reserved_gpio`. A valid chip GPIO alone does not establish board exposure.
4. Show declared but unavailable selector entries with concrete reasons, such as input-only, board-reserved, role/output conflict, memory use or active console/driver ownership. Do not hide an arbitrary firmware subset.
5. Validate polarity, mode/pulse bounds and rule conflicts before explicit application; repeat relevant checks at boot and restore. Release old roles/outputs safely before transferring ownership.

Strapping, pad-JTAG and UART labels alone are not blanket exclusions. They can require electrical care; they do not justify a second static whitelist or an “expert override” around actual ownership checks. This does not permit taking over an active console, flash bus or another configured driver.

The C3 target uses its native USB console, protecting GPIO18/19 while freeing UART GPIO20/21 when otherwise unowned. This is target-wide, not a SuperMini-specific build. ROM and an older installed bootloader can still use UART or affect pad levels before application startup. An application-only update does not change that bootloader. USB console selection does not guarantee quiet pads throughout power-up/reset.

## Electrical safety and recovery

Keep arbitrary pins untouched on generic first boot. For explicitly configured outputs/LEDs, latch inactive before enabling drive. External bias/driver circuitry must prevent unintended relay activation through power ramp, ROM, bootloader, reset and brownout; firmware cannot guarantee those intervals. Validate actual wiring/polarity and startup waveforms with an isolated load before any access deployment. Templates and SDK capability checks are not electrical certification.

The retained optional recovery behavior requires a stable release before arming, 50-ms debounce and a three-second hold, with one AP request per press. Wi-Fi work uses the existing event task outside the local decision worker/mutex. Recovery preserves Wi-Fi/authentication/pairing/rules and never bypasses login or factory-resets the device. An LED is solid for local health and blinks in 500-ms phases during update/fault. The existing worker hosts these bounded services; classic ESP32 input-only GPIO34–39 require external bias rather than internal pulls. These behavior descriptions preserve the checkpoint's service contract and add no fresh physical evidence.

Board/template changes must preserve unrelated settings. Incompatible role/relay overlaps reject; assignments must be deliberately removed/reassigned instead of silently rewired. Relay-wiring changes retain explicit grant review. No template is automatically applied to a configured controller, and no firmware/source branch is selected by board name.

## Superseded development policy — historical only

Before ADR-031, `skac_hardware` added fixed target exclusions for memory candidates, all strap pads, pad JTAG and UART console. The old C3 policy left only GPIO0/1/3/10 as relay choices and excluded the SuperMini LED8/BOOT9 roles. ADR-030 also placed LED/button setup in a separate form. Those choices and their earlier test results are historical evidence, not current authority or an acceptance requirement.

The prior policy inventory came from the pinned ESP-IDF v6.0.3 source and documented target facts, including GPIO capability/register headers. ADR-031 changes the policy interpretation: real capabilities and actual memory/driver ownership are checked, while board wiring and optional roles come from the template. It does not claim earlier tests validated this correction. Schema/migration/ownership diagnostics, target builds and authorized device results for this correction are tracked in IMPLEMENTATION_STATUS.md. Physical electrical/boot certification remains separate.
