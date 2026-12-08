# ESP32-C5 build qualification

ESP32-C5 uses [ESP-IDF v6.0.3](https://github.com/espressif/esp-idf/tree/76f5dedd9950a3012fee8fb7d5586df21fc67802) and its [target lock](../../config/locks/esp32c5.lock) on the shared `4m-dev-v2` layout. It uses binary target ID 5 and template name `esp32c5`. Prior IDs, schemas and cross-target restore checks remain in use. The private beta installer remains ESP32 and ESP32-C3.

- **Radio.** The pinned SDK compiles 5 GHz Wi-Fi capability, three NimBLE links and Wi-Fi/BLE software coexistence. The controller reserves memory for two links at startup. SKAC leaves STA band selection to the SDK and configures the recovery AP on channel 1. Wi-Fi uses ten static RX buffers. Check 2.4 GHz and 5 GHz association and BLE coexistence on an isolated board. [Espressif coexistence guide](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c5/api-guides/coexist.html)
- **GPIO.** The pinned SDK declares GPIO0–28 output-capable. Use the actual SDK peripheral and flash reservations with the module's runtime template. The configured UART0 uses GPIO11/12 and USB Serial/JTAG uses GPIO13/14. Module exposure and wiring require board verification.
- **OTA.** The build uses DIO, 4 MB and 80 MHz. The bootloader starts at `0x2000`, the partition table at `0x8000`, initial OTA data at `0x30000` and the app at `0x40000`. The app and bootloader use chip ID 23. OTA keeps the shared chip, project and layout checks and rollback configuration.

## Local native build

| Measurement | Bytes |
| --- | ---: |
| Application image | 1,658,480 |
| Each OTA slot | 1,900,544 |
| Space left per slot | 242,064 |
| Bootloader and remaining space below the partition table | 22,592 used, 1,984 left |
| Static initialized data plus BSS | 84,137 |
| HP SRAM used and remaining, including code | 184,809 used, 136,119 left of 320,928 |

## Reproduce the checks

Use the [pinned SDK environment](../DEVELOPMENT.md#sdk-and-isolated-builds). `scripts/build.sh esp32c5` prints the native build path. Run `python3 -m esp_idf_size <path>/skac.map` for static memory. For an isolated sealed build:

```sh
export SKAC_CANDIDATE_DIR=/tmp/skac-c5-qualification
scripts/build.sh esp32c5 --candidate
python3 scripts/package-installer.py --verify-build esp32c5 "$SKAC_CANDIDATE_DIR/esp32c5"
```

Qualification checks image headers, digests, offsets, partition table and slot fit. The linker budget leaves runtime heap and physical boot, relay, OTA and keypad behavior for bench measurements.
