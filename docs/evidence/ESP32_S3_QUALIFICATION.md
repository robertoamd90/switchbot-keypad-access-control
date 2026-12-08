# ESP32-S3 build qualification

ESP32-S3 is build-validated with the existing ESP-IDF v6.0.3 pin at `76f5dedd9950a3012fee8fb7d5586df21fc67802` and the target's [dependency lock](../../config/locks/esp32s3.lock). The two-target private beta installer remains ESP32 and ESP32-C3. Physical ESP32-S3 acceptance is pending.

## Configuration and assumptions

- **Radio.** The shared profile compiles NimBLE with three links, six S3 controller activities and Wi-Fi/BLE coexistence enabled. Wi-Fi uses the SDK's ten static RX buffers. The ESP32-specific reduction and the ESP32-C3-specific credential and JSON limits stay on their original targets. The S3 uses the shared limits of 128 saved credential mappings and 132 rules including Lock. These are build settings pending workload tests.
- **GPIO.** Use the SDK's 64-bit GPIO capability masks and live peripheral/flash reservations, then apply the runtime template's exposure and module reservations. The chip mask includes GPIO0–21 and GPIO26–48. The built profile uses UART0 as primary console and USB Serial/JTAG as secondary. Reserve their SDK-defined GPIO43/44 and GPIO19/20 respectively. Wiring, strap behavior and module-specific flash or PSRAM connections still need board evidence. Keep pads occupied by module memory out of the template's usable pins. No board template is selected on first boot. [Espressif S3 GPIO guidance](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32s3/api-reference/peripherals/gpio.html)
- **Image and OTA.** The shared `4m-dev-v2` partition CSV fits the SDK's DIO, 4 MB, 80 MHz S3 profile. The generated flash map is bootloader `0x0`, partition table `0x8000`, initial OTA data `0x30000` and application `0x40000`. The two app slots start at `0x40000` and `0x210000`. The existing OTA upload compares the incoming header's chip ID with the running image and checks the SKAC project and layout. The application build enables rollback. The generated S3 header uses chip ID 9.
- **Compatibility.** S3 templates and backups carry `esp32s3` and the binary target ID 3. Existing target IDs, schemas and cross-target rejection are preserved. The shared profile builds without PSRAM enabled. Module flash and boot behavior require physical validation.

## Native build measurements

Local GNU 15.2.0 build using the pinned SDK. Memory counts are from the `skac.map` report produced by `python3 -m esp_idf_size` in the SDK environment.

| Measurement | Bytes |
| --- | ---: |
| Application image | 1,335,680 |
| Each OTA slot | 1,900,544 |
| Space left per slot | 564,864 |
| Bootloader image below partition table | 21,264 |
| Static initialized data plus BSS in DIRAM | 80,173 |
| Total used DIRAM including executable sections | 160,020 of 341,760 |
| Remaining linker-reported DIRAM | 181,740 |
| Dedicated IRAM | 16,384 of 16,384 |

The separate local sealed build from `b7d4e9f` also passed image verification. Its application was 1,335,696 bytes with 564,848 bytes left per slot.

The remaining linker-reported memory is a static budget. Free heap, largest block and minimum heap after Wi-Fi, BLE and local services start require bench measurements. The physical run must also verify output safety, Touch association and events, coexistence, and OTA/rollback on an isolated board.

## Reproduce the build and image checks

Activate the pinned SDK as described in [Development](../DEVELOPMENT.md#sdk-and-isolated-builds). `scripts/build.sh esp32s3` prints the native build directory containing `skac.map` and `skac.bin`. For packaging compatibility, use a separate sealed build from a clean checkout:

```sh
export SKAC_CANDIDATE_DIR=/tmp/skac-s3-qualification
scripts/build.sh esp32s3 --candidate
python3 scripts/package-installer.py --verify-build esp32s3 "$SKAC_CANDIDATE_DIR/esp32s3"
```

Qualification verifies the commit, dependency lock, chip identity, offsets, bootloader and application headers and digests, partition table and slot fit. The private CI job follows the same steps. Candidate assembly still uses only the ESP32 and ESP32-C3 inputs. Host regressions cover S3 identity and cross-target restore rejection, GPIOs above 31 and the packaging boundary.
