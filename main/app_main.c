// SPDX-License-Identifier: GPL-3.0-only
#include "esp_log.h"
#include "nvs_flash.h"
#include "skac_config.h"
#include "skac_store_nvs.h"
#include "skac_hardware.h"
#include "wifi_manager.h"
#include "auth_manager.h"
#include "web_manager.h"
#include "touch_manager.h"
#include "sdkconfig.h"

#ifdef SKAC_DEVICE_HTTP_TEST
void skac_lab_http_test_start(void);
#endif
#ifdef SKAC_DEVICE_BLE_TEST
void skac_lab_ble_test_start(void);
#endif

void app_main(void)
{
    // Ordinary NVS is allowed for local V1 settings. Never erase on init errors.
    // Explicit partition init avoids implicit key-generation/eFuse provisioning.
    esp_err_t err=nvs_flash_init_partition("nvs");
    if (err!=ESP_OK) { ESP_LOGE("skac","Settings storage unavailable; no automatic erase"); return; }
    auth_manager_init();
    // Missing/unsafe hardware must not prevent configuration access. No GPIO
    // writer is called here; all outputs remain unassigned/inactive.
#if CONFIG_IDF_TARGET_ESP32
    const skac_target_t target=SKAC_TARGET_ESP32;
#elif CONFIG_IDF_TARGET_ESP32C3
    const skac_target_t target=SKAC_TARGET_ESP32C3;
#else
#error "Initial SKAC targets are ESP32 and ESP32-C3"
#endif
    skac_config_t config;
    err=nvs_flash_init_partition("config");
    skac_result_t result=err==ESP_OK ? skac_store_nvs_load(target,&config) : SKAC_STORAGE_ERROR;
    if (result==SKAC_NOT_FOUND) skac_config_defaults(target,&config);
    const skac_hardware_policy_t policy=skac_hardware_native_policy(0,0,false);
    if ((result!=SKAC_OK && result!=SKAC_NOT_FOUND) ||
        skac_hardware_validate(&config,&policy,NULL)!=SKAC_OK)
        ESP_LOGW("skac","Hardware settings unavailable or unconfirmed; configure before enabling outputs");
    // Match BBB: authentication is optional and does not gate Wi-Fi setup.
    wifi_init(false);
    err=touch_manager_start();
    if (err!=ESP_OK) ESP_LOGE("skac","Touch BLE unavailable; local configuration remains available");
    err=web_manager_start();
    if (err!=ESP_OK) ESP_LOGE("skac","Local HTTP server unavailable");
    else {
        ESP_LOGI("skac","Local configuration started; no physical outputs enabled");
#ifdef SKAC_DEVICE_HTTP_TEST
        skac_lab_http_test_start();
#endif
#ifdef SKAC_DEVICE_BLE_TEST
        skac_lab_ble_test_start();
#endif
    }
}
