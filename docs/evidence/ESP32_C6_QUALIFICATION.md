# ESP32-C6 build qualification

ESP32-C6 uses the ESP-IDF v6.0.3 pin at `76f5dedd9950a3012fee8fb7d5586df21fc67802` and the target's [dependency lock](../../config/locks/esp32c6.lock). The qualification is separate from the ESP32 and ESP32-C3 beta installer. Physical ESP32-C6 acceptance is pending.

## Configuration and assumptions

- **Radio.** The shared profile enables NimBLE central, peripheral, observer and broadcaster roles and Wi-Fi/BLE software coexistence. The C6 controller takes the three-link limit from the NimBLE configuration. The SDK reserves controller memory for two connections at startup. The third connection can require an allocation at runtime. Wi-Fi uses the SDK's ten static RX buffers. The C6 uses the shared limits of 128 saved credential mappings and 132 rules including Lock. [Pinned C6 BLE controller configuration](https://github.com/espressif/esp-idf/blob/76f5dedd9950a3012fee8fb7d5586df21fc67802/components/bt/controller/esp32c6/esp_bt_cfg.h) · [SDK configuration options](https://docs.espressif.com/projects/esp-idf/en/release-v6.0/esp32c6/api-reference/kconfig-reference.html)
- **GPIO.** The SDK capability masks cover GPIO0–30. Runtime validation checks SDK peripheral and flash reservations before applying the board template's available pins and reservations. The active UART0 console owns GPIO16/17 and the USB Serial/JTAG console owns GPIO12/13. Verify actual module exposure and flash wiring before creating a board template. Some SiP flash variants leave GPIO10/11 unbonded and dedicate GPIO24–30 to flash. [Espressif C6 GPIO guidance](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32c6/api-reference/peripherals/gpio.html)
- **Image and OTA.** The generated flash map is bootloader `0x0`, partition table `0x8000`, initial OTA data `0x30000` and application `0x40000`. The two app slots start at `0x40000` and `0x210000`. The C6 image header uses chip ID 13 and frequency code `0x0` for the SDK's DIO, 4 MB, 80 MHz profile. Rollback is enabled. The existing OTA upload compares chip ID against the running image and verifies the SKAC project and layout.
- **Compatibility.** C6 templates and backups carry `esp32c6` and the binary target ID 4. Existing IDs and schemas stay in use. Cross-target restores are rejected. The shared SDK defaults suffice for this build.

## Native build measurements

The local pinned-SDK build yields `skac.bin` and `skac.map`. Linker memory usage is reported by `python3 -m esp_idf_size` in the SDK environment.

| Measurement | Bytes |
| --- | ---: |
| Application image | 1,654,224 |
| Each OTA slot | 1,900,544 |
| Space left per slot | 246,320 |
| Bootloader image below partition table | 22,528 |
| Static initialized data plus BSS in DIRAM | 80,279 |
| Total used DIRAM including executable sections | 199,477 of 452,112 |
| Remaining linker-reported DIRAM | 252,635 |
| Reserved LP SRAM | 24 of 16,384 |

The remaining linker-reported memory is a static budget. Free heap, largest block and minimum heap after Wi-Fi, BLE and local services start require bench measurements. The physical run must also verify output safety, Touch association and events, coexistence, and OTA/rollback on an isolated board.

## Reproduce the build and image checks

Activate the pinned SDK as described in [Development](../DEVELOPMENT.md#sdk-and-isolated-builds). `scripts/build.sh esp32c6` prints the native build directory containing `skac.map` and `skac.bin`. For packaging compatibility, use a separate sealed build from a clean checkout:

```sh
export SKAC_CANDIDATE_DIR=/tmp/skac-c6-qualification
scripts/build.sh esp32c6 --candidate
python3 scripts/package-installer.py --verify-build esp32c6 "$SKAC_CANDIDATE_DIR/esp32c6"
```

Qualification checks the source commit, dependency lock, chip identity, offsets, bootloader and application headers and digests, partition table and slot fit. The private CI qualification matrix runs a separate C6 job. Beta assembly uses the ESP32 and ESP32-C3 inputs. Host regressions cover C6 identity, GPIO boundaries and cross-target rejection.
