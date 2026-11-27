// SPDX-License-Identifier: GPL-3.0-only
#include "skac_hardware.h"
#include "sdkconfig.h"
#include "esp_bit_defs.h"
#include "soc/soc_caps.h"

skac_hardware_policy_t skac_hardware_native_policy(uint64_t module_declared_mask,
    uint64_t extra_reserved_mask, bool module_confirmed)
{
#if CONFIG_IDF_TARGET_ESP32
    const skac_target_t target = SKAC_TARGET_ESP32;
#elif CONFIG_IDF_TARGET_ESP32C3
    const skac_target_t target = SKAC_TARGET_ESP32C3;
#else
#error "Hardware policy requires a reviewed target"
#endif
    return (skac_hardware_policy_t){
        .target=target, .valid_gpio_mask=SOC_GPIO_VALID_GPIO_MASK,
        .output_gpio_mask=SOC_GPIO_VALID_OUTPUT_GPIO_MASK,
        .module_declared_mask=module_declared_mask,
        .extra_reserved_mask=extra_reserved_mask, .module_confirmed=module_confirmed
    };
}
