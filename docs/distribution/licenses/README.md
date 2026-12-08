# Firmware notice texts for the distribution review

These are verbatim text copies of selected license or notice files reviewed for candidate `7bc077c`. Keep them with the [firmware inventory](../../FIRMWARE_NOTICES.md) and [project notices](../../../THIRD_PARTY_NOTICES.md) when assembling the companion download. The inventory identifies additional upstream license files to carry with the source inputs.

| Included text | Exact origin |
| --- | --- |
| [Apache-2.0](Apache-2.0.txt) | ESP-IDF `76f5dedd9950a3012fee8fb7d5586df21fc67802`, root `LICENSE`. The five pinned precompiled radio repositories carry the same Apache-2.0 terms. |
| [NimBLE NOTICE](NimBLE-NOTICE.txt) | `espressif/esp-nimble@6330413d856dd5427c14a3570e09b2e114d38c53`, `NOTICE`. |
| [TinyCrypt BSD](TinyCrypt-BSD.txt) | ESP-IDF pin, `components/bt/common/tinycrypt/LICENSE`. |
| [FreeRTOS MIT](FreeRTOS-MIT.txt) | ESP-IDF pin, `components/freertos/FreeRTOS-Kernel/LICENSE.md`. Kernel source identifies Amazon.com, Inc. or its affiliates as copyright holders and identifies Espressif modifications. Preserve those source notices. |
| [lwIP BSD](lwIP-BSD.txt) | `espressif/esp-lwip@c6f2f878e7b0f86033214b85547d579be43351e3`, `COPYING`. |
| [WPA terms](WPA-BSD-terms.txt), [WPA COPYING](WPA-COPYING.txt) | ESP-IDF pin, `components/wpa_supplicant/README` and `COPYING`. |
| [HTTP parser MIT](http-parser-MIT.txt) | ESP-IDF pin, `components/http_parser/LICENSE.txt`. |
| [cJSON MIT](cJSON-MIT.txt) | Managed package `espressif/cjson@1.7.19~2`, `cJSON/LICENSE`. Its root `LICENSE` contains the same text. |
| [ESP-MQTT BSD](ESP-MQTT-mqtt_msg-BSD.txt) | Managed package `espressif/mqtt@1.0.0`, `lib/mqtt_msg.c` license header. Also carry the package's Apache-2.0 `LICENSE` with its Copyright 2016 Tuan PM appendix and retain its per-file notices. |
| [GCC Runtime Library Exception](GCC-Runtime-Exception.txt) | Espressif Xtensa tool distribution `esp-15.2.0_20251204`, `share/licenses/gcc/COPYING.RUNTIME`. Carry the associated GPL text and retain the runtime source and toolchain notices as applicable. |

Retain Picolibc's complete notice catalog from the pinned SDK and the matched toolchain's `share/licenses/picolibc/`. For the generated root store, retain the pinned CA source and conversion inputs and provide the [MPL 2.0 text](https://www.mozilla.org/en-US/MPL/2.0/). Review this directory against the final linker evidence before delivery.
