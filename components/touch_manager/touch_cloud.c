// SPDX-License-Identifier: GPL-3.0-only
// Independent bounded client for observed manufacturer endpoints; P-020.
#include "touch_cloud.h"
#include "skac_crypto.h"
#include "esp_http_client.h"
#include "access_http_send.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cJSON.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define RESPONSE_MAX 8192
static void wipe_json(cJSON *item)
{
    if (!item) return;
    for (cJSON *child=item->child;child;child=child->next) wipe_json(child);
    if (cJSON_IsString(item) && item->valuestring)
        skac_crypto_zero(item->valuestring,strlen(item->valuestring));
}
static void dispose(cJSON *item) { wipe_json(item); cJSON_Delete(item); }
// Native setup admits one cloud worker at a time. Copy this safe diagnostic
// into job status before releasing that admission; never include server bodies.
static char cloud_error[200];
static cJSON *post_bounded(const char *url, cJSON *body, const char *token,
                          size_t maximum, const char *operation, const char **error)
{
    char *request=cJSON_PrintUnformatted(body), *response=NULL;
    size_t capacity=0, received=0;
    int http_status=-1, api_status=-1;
    int64_t announced=-1;
    unsigned pre_free=0, pre_largest=0;
    const char *reason="not enough memory for request";
    cJSON *result=NULL, *envelope=NULL;
    esp_http_client_handle_t client=NULL;
    bool gated=false;
    // The serialized request is the only copy needed by the transport. Release
    // the source tree before allocating HTTP/TLS state; login bodies contain
    // the user's password and would otherwise remain live for the whole call.
    dispose(body);
    body=NULL;
    if (!request) goto done;
    const esp_http_client_config_t configuration={.url=url,.method=HTTP_METHOD_POST,
        .crt_bundle_attach=esp_crt_bundle_attach,.timeout_ms=8000,.buffer_size=1024,
        .buffer_size_tx=2048,.disable_auto_redirect=true};
    // HTTPS actions are bounded by their 10 s timeout; never overlap two sessions.
    reason="another secure connection is in progress; retry";
    if (!access_tls_acquire(20000)) goto done;
    gated=true;
    reason="not enough memory for request";
    client=esp_http_client_init(&configuration);
    if (!client) goto done;
    reason="could not prepare request headers";
    if (esp_http_client_set_header(client,"Content-Type","application/json")!=ESP_OK ||
        esp_http_client_set_header(client,"Accept","application/json")!=ESP_OK ||
        (token && esp_http_client_set_header(client,"authorization",token)!=ESP_OK)) goto done;
    const size_t length=strlen(request);
    reason="TLS/network connection failed";
    // TLS buffers need byte-addressable RAM; ESP32 INTERNAL also counts IRAM.
    pre_free=(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    pre_largest=(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    ESP_LOGI("cloud","%s before TLS: free=%u largest=%u",operation,pre_free,pre_largest);
    if (esp_http_client_open(client,(int)length)!=ESP_OK) goto done;
    size_t sent=0;
    reason="request upload interrupted";
    while (sent<length) {
        const int written=esp_http_client_write(client,request+sent,(int)(length-sent));
        if (written<=0) goto done;
        sent+=(size_t)written;
    }
    skac_crypto_zero(request,length); cJSON_free(request); request=NULL;
    announced=esp_http_client_fetch_headers(client);
    http_status=esp_http_client_get_status_code(client);
    reason="response headers unavailable";
    if (announced<0) goto done;
    reason="server returned an HTTP error";
    if (http_status!=200) goto done;
    reason="response exceeds configured size limit";
    if (announced>(int64_t)maximum) goto done;
    // Allocate only after the handshake: a pre-reserved buffer competed with
    // the ~17 KiB TLS record buffer and caused login failures on hardware.
    // A known length is allocated once; unknown lengths grow from 2 KiB.
    capacity=announced>0 ? (size_t)announced+1 : (maximum+1<2048 ? maximum+1 : 2048);
    response=malloc(capacity);
    reason="not enough memory for response";
    if (!response) goto done;
    // IDF parser completion can precede application consumption of its cache.
    // Always drain read(), with one extra byte solely for overflow detection.
    for (;;) {
        if (received==capacity) {
            size_t grown=capacity*2;
            if (grown>maximum+1) grown=maximum+1;
            char *replacement=realloc(response,grown);
            reason="not enough memory while receiving response";
            if (!replacement) goto done;
            response=replacement; capacity=grown;
        }
        const int count=esp_http_client_read(client,response+received,(int)(capacity-received));
        reason="response download interrupted";
        if (count<0) goto done;
        if (!count) break;
        received+=(size_t)count;
        reason="response exceeds configured size limit";
        if (received>maximum) goto done;
    }
    reason="response incomplete";
    if (!esp_http_client_is_complete_data_received(client) ||
        (announced>0 && received!=(size_t)announced)) goto done;
    // Release TLS/socket buffers BEFORE allocating the JSON tree. Detach the
    // body below instead of creating a second complete device-list tree.
    esp_http_client_close(client); esp_http_client_cleanup(client); client=NULL;
    access_tls_release(); gated=false;
    reason="response contains invalid JSON";
    if (memchr(response,0,received)) goto done;
    response[received]=0;
    envelope=cJSON_Parse(response);
    skac_crypto_zero(response,capacity); free(response); response=NULL;
    reason="JSON invalid or not enough memory to decode it";
    if (!envelope) goto done;
    const cJSON *status=cJSON_GetObjectItemCaseSensitive(envelope,"statusCode");
    if (cJSON_IsNumber(status)) api_status=status->valueint;
    reason="server rejected the API request";
    if (api_status!=100) goto done;
    reason="unexpected response body format";
    result=cJSON_DetachItemFromObjectCaseSensitive(envelope,"body");
    if (!cJSON_IsObject(result)) { dispose(result); result=NULL; }
done:
    dispose(body);
    if (client) { esp_http_client_close(client); esp_http_client_cleanup(client); }
    if (gated) access_tls_release();
    dispose(envelope);
    if (request) { skac_crypto_zero(request,strlen(request)); cJSON_free(request); }
    if (response) { skac_crypto_zero(response,capacity); free(response); }
    ESP_LOGI("cloud","%s done: minimum free=%u",operation,
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    if (!result) {
        snprintf(cloud_error,sizeof(cloud_error),"%s: %s (HTTP %d, API %d, bytes %u/%lld, heap before TLS %u/%u, minimum %u)",
                 operation,reason,http_status,api_status,(unsigned)received,(long long)announced,
                 pre_free,pre_largest,(unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
        *error=cloud_error;
    }
    return result;
}

static int hex(char value)
{
    if (value>='0' && value<='9') return value-'0';
    if (value>='a' && value<='f') return value-'a'+10;
    if (value>='A' && value<='F') return value-'A'+10;
    return -1;
}
esp_err_t touch_cloud_login(const char *email, const char *password, touch_cloud_session_t *session, const char **error)
{
    esp_err_t result=ESP_FAIL;
    if (!session || !error) return ESP_ERR_INVALID_ARG;
    memset(session,0,sizeof(*session));
    char *token=session->token, *region=session->region;
    cJSON *request=NULL, *response=NULL;
    *error="Internet and a valid device clock are required for account setup";
    if (!email || !password || !email[0] || !password[0]) {
        *error="Account email and password are required";
        return ESP_ERR_INVALID_ARG;
    }
    // Wait only here, and observe the clock rather than a semaphore that could
    // be destroyed while the network worker applies a different NTP server.
    for (unsigned i = 0; i < 40 && time(NULL) < 1700000000; ++i)
        vTaskDelay(pdMS_TO_TICKS(250));
    if (time(NULL) < 1700000000) {
        *error = "Device clock unavailable. Check the NTP server in System → Wi-Fi & AP and retry.";
        goto done;
    }
    request=cJSON_CreateObject(); if (!request) goto done;
    cJSON_AddStringToObject(request,"clientId","5nnwmhmsa9xxskm14hd85lm9bm"); // public app identifier
    cJSON_AddStringToObject(request,"username",email); cJSON_AddStringToObject(request,"password",password);
    cJSON_AddStringToObject(request,"grantType","password"); cJSON_AddStringToObject(request,"verifyCode","");
    *error="SwitchBot login rejected or unavailable; check account details and internet access";
    response=post_bounded("https://account.api.switchbot.net/account/api/v1/user/login",request,NULL,RESPONSE_MAX,"SwitchBot login",error);
    request=NULL;
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(response,"access_token");
    if (!cJSON_IsString(value) || !value->valuestring[0] || strlen(value->valuestring)>=sizeof(session->token)) goto done;
    memcpy(token,value->valuestring,strlen(value->valuestring)); dispose(response); response=NULL;
    request=cJSON_CreateObject(); if (!request) goto done;
    *error="SwitchBot account profile request failed; check connectivity and retry";
    response=post_bounded("https://account.api.switchbot.net/account/api/v1/user/userinfo",request,token,RESPONSE_MAX,"SwitchBot profile",error);
    request=NULL;
    if (!response) goto done;
    *error="SwitchBot account profile did not include a usable region";
    value=cJSON_GetObjectItemCaseSensitive(response,"botRegion");
    if (!cJSON_IsString(value) || !value->valuestring[0] || strlen(value->valuestring)>=sizeof(session->region)) goto done;
    for (size_t i=0;i<strlen(value->valuestring);i++)
        if (value->valuestring[i]<'a' || value->valuestring[i]>'z') goto done;
    memcpy(region,value->valuestring,strlen(value->valuestring)); dispose(response); response=NULL;
    result=ESP_OK; *error=NULL;
done:
    dispose(request); dispose(response);
    if (result!=ESP_OK) skac_crypto_zero(session,sizeof(*session));
    return result;
}
esp_err_t touch_cloud_fetch_key(const touch_cloud_session_t *session, const uint8_t mac[6],
                               uint8_t key[16], uint8_t *slot, const char **error)
{
    esp_err_t result=ESP_FAIL;
    char url[128], compact_mac[13];
    cJSON *request=NULL, *response=NULL;
    if (key) skac_crypto_zero(key,16);
    if (slot) *slot=0;
    if (!key || !slot || !error || !mac) return ESP_ERR_INVALID_ARG;
    request=cJSON_CreateObject();
    *error="Account session unavailable; sign in again";
    if (!session || !session->token[0] || !session->region[0] || !request) goto done;
    for (size_t i=0;i<6;i++) snprintf(compact_mac+2*i,3,"%02X",mac[5-i]);
    cJSON_AddStringToObject(request,"device_mac",compact_mac); cJSON_AddStringToObject(request,"keyType","user");
    snprintf(url,sizeof(url),"https://wonderlabs.%s.api.switchbot.net/wonder/keys/v1/communicate",session->region);
    *error="Communication key unavailable; this Touch must belong to the SwitchBot account";
    response=post_bounded(url,request,session->token,RESPONSE_MAX,"SwitchBot key",error);
    request=NULL;
    const cJSON *communication=cJSON_GetObjectItemCaseSensitive(response,"communicationKey");
    const cJSON *key_value=cJSON_GetObjectItemCaseSensitive(communication,"key");
    const cJSON *key_id=cJSON_GetObjectItemCaseSensitive(communication,"keyId");
    if (!cJSON_IsString(key_value) || strlen(key_value->valuestring)!=32 || !cJSON_IsString(key_id)) goto done;
    const char *id=key_id->valuestring;
    if (!strncmp(id,"0x",2)) id+=2;
    if (strlen(id)!=2 || hex(id[0])<0 || hex(id[1])<0) goto done;
    *slot=(uint8_t)(16*hex(id[0])+hex(id[1]));
    for (size_t i=0;i<16;i++) {
        const int a=hex(key_value->valuestring[2*i]), b=hex(key_value->valuestring[2*i+1]);
        if (a<0 || b<0) goto done;
        key[i]=(uint8_t)(16*a+b);
    }
    result=ESP_OK; *error=NULL;
done:
    dispose(request); dispose(response);
    if (result!=ESP_OK) { skac_crypto_zero(key,16); *slot=0; }
    return result;
}

static bool parse_mac(const char *text, uint8_t out[6])
{
    unsigned digits=0; memset(out,0,6);
    for (size_t i=0;text[i];i++) {
        if (text[i]==':' || text[i]=='-') continue;
        int value=hex(text[i]); if (value<0 || digits>=12) return false;
        const unsigned index=5-digits/2;
        out[index]=(uint8_t)((out[index]<<4)|(unsigned)value); ++digits;
    }
    return digits==12;
}
esp_err_t touch_cloud_devices(const touch_cloud_session_t *session,
    touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX], size_t *count, const char **error)
{
    if (count) *count=0;
    if (!count || !devices || !error) return ESP_ERR_INVALID_ARG;
    *error="Could not load SwitchBot devices; retry the account connection";
    char url[128];
    if (!session || !session->region[0] || !session->token[0]) return ESP_ERR_INVALID_STATE;
    cJSON *request=cJSON_CreateObject(); if (!request) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(request,"required_type","All");
    snprintf(url,sizeof(url),"https://wonderlabs.%s.api.switchbot.net/wonder/device/v3/getdevice",session->region);
    cJSON *response=post_bounded(url,request,session->token,32768,"SwitchBot devices",error);
    request=NULL;
    cJSON *items=cJSON_GetObjectItemCaseSensitive(response,"Items"), *item=NULL;
    esp_err_t result=ESP_FAIL;
    if (!cJSON_IsArray(items)) { if (response) *error="SwitchBot devices: response has no Items list"; goto done; }
    cJSON_ArrayForEach(item,items) {
        const cJSON *mac=cJSON_GetObjectItemCaseSensitive(item,"device_mac"),
                    *name=cJSON_GetObjectItemCaseSensitive(item,"device_name");
        uint8_t address[6];
        if (!cJSON_IsString(mac) || !parse_mac(mac->valuestring,address)) continue;
        if (*count>=TOUCH_ACCOUNT_DEVICES_MAX) { *error="Account device list exceeds the current 32-device buffer"; goto done; }
        touch_cloud_device_t *device=&devices[(*count)++]; memcpy(device->mac,address,6);
        snprintf(device->name,sizeof(device->name),"%s",cJSON_IsString(name) && name->valuestring[0] ? name->valuestring : "Keypad Touch");
    }
    result=ESP_OK; *error=NULL;
done:
    dispose(response); if (result!=ESP_OK) *count=0;
    return result;
}
esp_err_t touch_cloud_key(const char *email, const char *password, const uint8_t mac[6],
                         uint8_t key[16], uint8_t *slot, const char **error)
{
    if (!key || !slot || !error || !mac) return ESP_ERR_INVALID_ARG;
    touch_cloud_session_t session={0};
    esp_err_t result=touch_cloud_login(email,password,&session,error);
    if (result==ESP_OK) result=touch_cloud_fetch_key(&session,mac,key,slot,error);
    else { skac_crypto_zero(key,16); *slot=0; }
    skac_crypto_zero(&session,sizeof(session)); return result;
}
