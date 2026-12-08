# ESP32-C3 QEMU HTTP(S) transport bench

Standalone emulated bench behind the C3 stack and heap figures in [HTTP action resource measurements](../../../docs/evidence/HTTP_ACTION_RESOURCES.md#esp32-c3-emulated-transport). It is not part of CI.

The bench compiles the unmodified production `access_http_send.c` and header, with a shim that defines only `ACCESS_HTTP_DATA_SIZE`. It adds the project SDK defaults plus a UART console, the QEMU OpenETH interface and a synthetic CA as the only custom bundle entry. A task with the selected stack size sends one POST each to a plaintext loopback endpoint, a trusted HTTPS endpoint and an HTTPS endpoint with the wrong name. It prints free heap before, during and after each request and the task's stack high-water mark.

## Run

Requirements: exported ESP-IDF v6.0.3, OpenSSL, and Espressif QEMU 9.2.2 for RISC-V (`python $IDF_PATH/tools/idf_tools.py install qemu-riscv32`).

```sh
python3 tests/qemu/http_tls/bench.py              # selected 6,144-byte worker stack
python3 tests/qemu/http_tls/bench.py --stack 4096 # recorded TLS overflow
python3 tests/qemu/http_tls/bench.py --plaintext-max # maximum URL, headers and body
python3 tests/qemu/http_tls/bench.py --build-only
```

`SKAC_QEMU_BENCH` selects a work directory without whitespace (default `/tmp/skac-http-qemu`). `SKAC_QEMU` selects the emulator binary. The script generates the synthetic certificates, builds the image, and only contacts local endpoints through QEMU port forwarding.

## Scope

QEMU has no Wi-Fi, BLE, MQTT, web server or SKAC application tasks, and the RISC-V results do not apply to the Xtensa ESP32. Heap figures describe this isolated image, not the integrated firmware. Use them to size the worker stack, not as hardware acceptance.
