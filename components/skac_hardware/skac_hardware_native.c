// SPDX-License-Identifier: GPL-3.0-only
#include "skac_hardware.h"
#include "sdkconfig.h"
#include "esp_bit_defs.h"
#include "soc/soc_caps.h"
#include "soc/io_mux_reg.h"
#include "soc/uart_pins.h"
#include "esp_private/esp_gpio_reserve.h"

skac_hardware_policy_t skac_hardware_native_policy(uint64_t module_declared_mask,
    uint64_t extra_reserved_mask, bool module_confirmed)
{
#if CONFIG_IDF_TARGET_ESP32
    const skac_target_t target = SKAC_TARGET_ESP32;
#elif CONFIG_IDF_TARGET_ESP32C3
    const skac_target_t target = SKAC_TARGET_ESP32C3;
#elif CONFIG_IDF_TARGET_ESP32S3
    const skac_target_t target = SKAC_TARGET_ESP32S3;
#elif CONFIG_IDF_TARGET_ESP32C6
    const skac_target_t target = SKAC_TARGET_ESP32C6;
#elif CONFIG_IDF_TARGET_ESP32C5
    const skac_target_t target = SKAC_TARGET_ESP32C5;
#else
#error "Hardware policy requires a reviewed target"
#endif
    uint64_t occupied=0;
    for(unsigned pin=0;pin<64;pin++)
        if((SOC_GPIO_VALID_GPIO_MASK&(UINT64_C(1)<<pin)) && esp_gpio_is_reserved(UINT64_C(1)<<pin))
            occupied|=UINT64_C(1)<<pin;
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED && defined(USB_INT_PHY0_DM_GPIO_NUM)
    occupied|=(UINT64_C(1)<<USB_INT_PHY0_DM_GPIO_NUM)|(UINT64_C(1)<<USB_INT_PHY0_DP_GPIO_NUM);
#endif
#if (CONFIG_IDF_TARGET_ESP32S3 || CONFIG_IDF_TARGET_ESP32C6 || CONFIG_IDF_TARGET_ESP32C5) && CONFIG_ESP_CONSOLE_UART_DEFAULT
    // The selected S3, C6 and C5 candidates use UART0 as their primary console.
    // The SDK reservation registry does not reserve the ROM/default UART pins.
    occupied|=(UINT64_C(1)<<U0TXD_GPIO_NUM)|(UINT64_C(1)<<U0RXD_GPIO_NUM);
#endif
    return (skac_hardware_policy_t){
        .target=target, .valid_gpio_mask=SOC_GPIO_VALID_GPIO_MASK,
        .output_gpio_mask=SOC_GPIO_VALID_OUTPUT_GPIO_MASK,
        .module_declared_mask=module_declared_mask,
        .extra_reserved_mask=extra_reserved_mask, .platform_reserved_mask=occupied, .module_confirmed=module_confirmed
    };
}
