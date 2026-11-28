# Runtime board templates

These files are runtime data, not compiled firmware profiles. Apply their JSON in Hardware → Board template. They declare exposed and reserved GPIO only and never create outputs, rules or actions.

`esp32c3-supermini.json` describes the common two-row SuperMini layout: GPIO0–10,20,21, with GPIO8 (onboard LED) and GPIO9 (BOOT) reserved from relay assignment. Sources inspected 2026-11-28: [supplier support pinout](https://www.auscomtech.com.au/support/guides/esp32-c3-supermini-development-board-arduino-setup-pinout-wifi-troubleshooting/) and [Apache NuttX board documentation](https://nuttx.incubator.apache.org/docs/latest/platforms/risc-v/esp32c3/boards/esp32c3-supermini/index.html). The SKAC-authored JSON summarizes hardware facts; no source code, images or vendor text is imported. SuperMini variants exist; match actual silkscreen/wiring before use. Declared pins remain subject to firmware SoC/peripheral restrictions; the current conservative C3 relay choices are 0,1,3,10. Reserving LED/BOOT does not enable a status LED or software recovery feature.

The maintainer authorized applying this profile to the connected C3 test controller. Its existing output assignment, Wi-Fi and Touch association were preserved; no access action was executed. This is not a general electrical compatibility certification.
