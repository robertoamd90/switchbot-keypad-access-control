// SPDX-License-Identifier: GPL-3.0-only
// Opt-in isolated USB test. No NVS writes, account requests or relay actions.
#include "touch_manager.h"
#include "skac_touch.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <string.h>
static void run(void *argument)
{
    (void)argument;
    vTaskDelay(pdMS_TO_TICKS(1500));
    const uint8_t key[16]={1,2,3}, nonce[12]={4,5,6}, body[8]={0x0f,0x4e,1,3,4,0x80,0x20,0};
    uint8_t cipher[16], tag[2], plain[16], zero[16]={0};
    bool valid=skac_touch_seal(key,nonce,body,sizeof(body),cipher,tag)==SKAC_OK &&
        skac_touch_open(key,nonce,cipher,sizeof(body),tag,plain)==SKAC_OK && !memcmp(plain,body,sizeof(body));
    tag[0]^=1;
    valid=valid && skac_touch_open(key,nonce,cipher,sizeof(body),tag,plain)==SKAC_DENIED && !memcmp(plain,zero,16);
    ESP_LOGI("ble-test","Native GCM roundtrip/tag rejection: %s",valid ? "PASS" : "FAIL");
    cJSON *snapshot=touch_manager_export();
    const bool ready=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(snapshot,"ready"));
    cJSON_Delete(snapshot);
    const bool scanning=ready && touch_manager_scan()==ESP_OK;
    ESP_LOGI("ble-test","Native active scan start: %s",scanning ? "PASS" : "FAIL");
    vTaskDelay(pdMS_TO_TICKS(6500));
    snapshot=touch_manager_export();
    const bool complete=scanning && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(snapshot,"scanning")) &&
        cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(snapshot,"ready"));
    cJSON_Delete(snapshot);
    ESP_LOGI("ble-test","Native scan completion/host ready: %s",complete ? "PASS" : "FAIL");
    ESP_LOGI("ble-test","No pairing, account request, credential logging or GPIO action performed");
    vTaskDelete(NULL);
}
void skac_lab_ble_test_start(void) { if (xTaskCreate(run,"ble-test",6144,NULL,3,NULL)!=pdPASS) ESP_LOGE("ble-test","Task unavailable"); }
