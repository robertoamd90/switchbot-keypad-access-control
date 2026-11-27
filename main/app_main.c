// SPDX-License-Identifier: GPL-3.0-only
#include "esp_log.h"
#include "esp_timer.h"
#include "skac_console.h"
#include "nvs_flash.h"
#include "skac_config.h"
#include "skac_hardware.h"
#include "skac_store_nvs.h"
#include "sdkconfig.h"

static void diagnostic(skac_diagnostic_code_t code)
{
    (void)skac_console_emit(code, (uint64_t)esp_timer_get_time() / 1000u);
}

void app_main(void)
{
    // Deliberately no GPIO, BLE, network listener or secret storage initialization.
    // A missing/corrupt store never causes automatic erasure or output activation.
    const esp_err_t err = nvs_flash_init_partition("config");
    if (err != ESP_OK) {
        diagnostic(SKAC_DIAG_STORAGE_UNAVAILABLE);
        ESP_LOGE("skac", "Configuration storage unavailable; outputs remain disabled");
        return;
    }
#if CONFIG_IDF_TARGET_ESP32
    const skac_target_t target = SKAC_TARGET_ESP32;
#elif CONFIG_IDF_TARGET_ESP32C3
    const skac_target_t target = SKAC_TARGET_ESP32C3;
#else
#error "SKAC currently compiles only for the initial ESP32/ESP32-C3 targets"
#endif
    skac_config_t config;
    const skac_result_t result = skac_store_nvs_load(target, &config);
    if (result == SKAC_NOT_FOUND) {
        skac_config_defaults(target, &config);
        diagnostic(SKAC_DIAG_CONFIG_MISSING);
        ESP_LOGI("skac", "Unconfigured device; ownership provisioning not implemented");
    } else if (result != SKAC_OK) {
        diagnostic(SKAC_DIAG_CONFIG_REJECTED);
        ESP_LOGE("skac", "Configuration rejected; serial recovery required; outputs disabled");
        return;
    }
    const skac_hardware_policy_t policy = skac_hardware_native_policy(0, 0, false);
    if (skac_hardware_validate(&config, &policy, NULL) != SKAC_OK) {
        diagnostic(SKAC_DIAG_HARDWARE_UNCONFIRMED);
        ESP_LOGE("skac", "Hardware configuration unconfirmed or unsafe; outputs disabled");
        return;
    }
    diagnostic(SKAC_DIAG_FOUNDATION_READY);
    ESP_LOGI("skac", "Development foundation ready; all access outputs remain disabled");
}
