// SPDX-License-Identifier: GPL-3.0-only
#include "esp_log.h"
#include "nvs_flash.h"
#include "skac_config.h"
#include "wifi_manager.h"
#include "auth_manager.h"
#include "web_manager.h"
#include "touch_manager.h"
#include "access_manager.h"
#include "access_history.h"
#include "skac_resources.h"
#include "sdkconfig.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_crypto_lock.h"
#include "soc/soc_caps.h"
#if SOC_SHA_SUPPORT_PARALLEL_ENG
#include "sha/sha_parallel_engine.h"
#endif

#ifdef SKAC_DEVICE_HTTP_TEST
void skac_lab_http_test_start(void);
#endif
#ifdef SKAC_DEVICE_BLE_TEST
void skac_lab_ble_test_start(void);
#endif

// The existing bootloader enables rollback: confirm only after essential local
// services are healthy. Network/broker/cloud availability is not a boot gate.
// An unhealthy image stays unconfirmed, so a reboot rolls back; it is confirmed
// as soon as it becomes healthy, e.g. after the administrator restores a
// profile that a format change made unreadable (ADR-042).
static void confirm_boot(void *argument)
{
    (void)argument;const esp_partition_t *running=esp_ota_get_running_partition();
    esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;
    if(running&&esp_ota_get_state_partition(running,&state)==ESP_OK&&state==ESP_OTA_IMG_PENDING_VERIFY){
        for(unsigned attempt=0;;attempt++){
            // A failed confirmation is retried: the image must not stay
            // pending (edits and OTA refused) while it is healthy.
            if(auth_manager_status()==ESP_OK&&access_manager_healthy()&&touch_manager_healthy()){
                if(esp_ota_mark_app_valid_cancel_rollback()==ESP_OK){ESP_LOGI("skac","Firmware boot confirmed after local service startup");break;}
                if(attempt%50==0)ESP_LOGE("skac","Firmware boot confirmation failed; retrying");
            }else if(attempt==50)ESP_LOGE("skac","Local startup unhealthy; firmware stays unconfirmed for rollback until it becomes healthy");
            vTaskDelay(pdMS_TO_TICKS(attempt<50?200:1000));
        }
    }
    vTaskDelete(NULL);
}

// The SDK allocates these crypto locks on first use and never frees them.
// Created inside the first TLS session, they land between transient TLS
// buffers and permanently split the largest free block (34.8 KB -> 13.3 KB
// measured on ESP32). Creating them at boot keeps that region contiguous.
static void reserve_crypto_locks(void)
{
#if SOC_MPI_SUPPORTED
    esp_crypto_mpi_lock_acquire(); esp_crypto_mpi_lock_release();
#endif
#if SOC_AES_GDMA || SOC_SHA_GDMA
    esp_crypto_sha_aes_lock_acquire(); esp_crypto_sha_aes_lock_release();
#endif
#if SOC_SHA_SUPPORT_PARALLEL_ENG
    // One engine each for SHA-1, SHA-256 and SHA-384/512.
    const esp_sha_type engines[]={SHA1,SHA2_256,SHA2_384};
    for(size_t i=0;i<sizeof(engines)/sizeof(engines[0]);i++)
        if(esp_sha_try_lock_engine(engines[i]))esp_sha_unlock_engine(engines[i]);
#endif
}

void app_main(void)
{
    skac_resources_init();
    reserve_crypto_locks();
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
#elif CONFIG_IDF_TARGET_ESP32S3
    const skac_target_t target=SKAC_TARGET_ESP32S3;
#elif CONFIG_IDF_TARGET_ESP32C6
    const skac_target_t target=SKAC_TARGET_ESP32C6;
#elif CONFIG_IDF_TARGET_ESP32C5
    const skac_target_t target=SKAC_TARGET_ESP32C5;
#else
#error "No reviewed SKAC target identity for this SoC"
#endif
    // Runtime hardware and local rules share one versioned access profile.
    // Legacy hardware-store code remains tested but is not a second live source.
    err=nvs_flash_init_partition("config");
    if(err!=ESP_OK)ESP_LOGE("skac","Access settings unavailable; outputs remain unconfigured");
    // Match BBB: authentication is optional and does not gate Wi-Fi setup.
    wifi_init(false);
    if(access_history_start()!=ESP_OK)ESP_LOGE("skac","Access history storage unavailable");
    err=access_manager_start(target);
    if(err!=ESP_OK)ESP_LOGE("skac","Local action service unavailable; outputs remain inactive or faulted");
    err=touch_manager_start();
    if (err!=ESP_OK) ESP_LOGE("skac","Touch BLE unavailable; local configuration remains available");
    access_manager_start_mqtt();
    err=web_manager_start();
    if (err!=ESP_OK) ESP_LOGE("skac","Local HTTP server unavailable");
    else {
        ESP_LOGI("skac","Local configuration and access services started");
        if(xTaskCreate(confirm_boot,"confirm-boot",2048,NULL,3,NULL)!=pdPASS)ESP_LOGE("skac","Could not start firmware boot confirmation");
#ifdef SKAC_DEVICE_HTTP_TEST
        skac_lab_http_test_start();
#endif
#ifdef SKAC_DEVICE_BLE_TEST
        skac_lab_ble_test_start();
#endif
    }
}
