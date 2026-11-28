// SPDX-License-Identifier: GPL-3.0-only
// Independent bounded client for observed manufacturer endpoints; P-020.
#include "touch_cloud.h"
#include "skac_crypto.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_netif_sntp.h"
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
static cJSON *post(const char *url, const cJSON *body, const char *token)
{
    char *request=cJSON_PrintUnformatted(body), *response=calloc(1,RESPONSE_MAX+1);
    cJSON *result=NULL;
    if (!request || !response) goto done;
    const esp_http_client_config_t configuration={.url=url,.method=HTTP_METHOD_POST,
        .crt_bundle_attach=esp_crt_bundle_attach,.timeout_ms=8000,.buffer_size=1024,
        .buffer_size_tx=2048,.disable_auto_redirect=true};
    esp_http_client_handle_t client=esp_http_client_init(&configuration);
    if (!client) goto done;
    esp_http_client_set_header(client,"Content-Type","application/json");
    esp_http_client_set_header(client,"Accept","application/json");
    if (token) esp_http_client_set_header(client,"authorization",token);
    const size_t length=strlen(request);
    if (esp_http_client_open(client,(int)length)!=ESP_OK) goto close;
    size_t sent=0;
    while (sent<length) {
        const int written=esp_http_client_write(client,request+sent,(int)(length-sent));
        if (written<=0) goto close;
        sent+=(size_t)written;
    }
    const int64_t announced=esp_http_client_fetch_headers(client);
    if (announced<0 || announced>RESPONSE_MAX || esp_http_client_get_status_code(client)!=200) goto close;
    size_t received=0;
    while (!esp_http_client_is_complete_data_received(client)) {
        if (received==RESPONSE_MAX) goto close;
        const int count=esp_http_client_read(client,response+received,(int)(RESPONSE_MAX-received));
        if (count<0) goto close;
        if (!count) { if (!esp_http_client_is_complete_data_received(client)) goto close; break; }
        received+=(size_t)count;
    }
    if (memchr(response,0,received)) goto close;
    response[received]=0;
    cJSON *envelope=cJSON_Parse(response);
    const cJSON *status=cJSON_GetObjectItemCaseSensitive(envelope,"statusCode");
    const cJSON *payload=cJSON_GetObjectItemCaseSensitive(envelope,"body");
    if (cJSON_IsNumber(status) && status->valuedouble==100 && cJSON_IsObject(payload))
        result=cJSON_Duplicate(payload,true);
    dispose(envelope);
close:
    esp_http_client_close(client); esp_http_client_cleanup(client);
done:
    if (request) { skac_crypto_zero(request,strlen(request)); cJSON_free(request); }
    if (response) { skac_crypto_zero(response,RESPONSE_MAX+1); free(response); }
    return result;
}
static int hex(char value)
{
    if (value>='0' && value<='9') return value-'0';
    if (value>='a' && value<='f') return value-'a'+10;
    if (value>='A' && value<='F') return value-'A'+10;
    return -1;
}
esp_err_t touch_cloud_key(const char *email, const char *password, const uint8_t mac[6],
                         uint8_t key[16], uint8_t *slot, const char **error)
{
    static bool time_initialized;
    esp_err_t result=ESP_FAIL;
    char token[1537]={0}, region[9]={0}, url[128], compact_mac[13];
    cJSON *request=NULL, *response=NULL;
    skac_crypto_zero(key,16); *slot=0;
    *error="Internet and a valid device clock are required for account setup";
    if (!time_initialized) {
        esp_sntp_config_t configuration=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        if (esp_netif_sntp_init(&configuration)!=ESP_OK) goto done;
        time_initialized=true;
    }
    // Wait only in the independent provisioning worker, never local events.
    if (time(NULL)<1700000000 && esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000))!=ESP_OK) goto done;
    request=cJSON_CreateObject(); if (!request) goto done;
    cJSON_AddStringToObject(request,"clientId","5nnwmhmsa9xxskm14hd85lm9bm"); // public app identifier
    cJSON_AddStringToObject(request,"username",email); cJSON_AddStringToObject(request,"password",password);
    cJSON_AddStringToObject(request,"grantType","password"); cJSON_AddStringToObject(request,"verifyCode","");
    *error="SwitchBot login rejected or unavailable; check account details and internet access";
    response=post("https://account.api.switchbot.net/account/api/v1/user/login",request,NULL);
    dispose(request); request=NULL;
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(response,"access_token");
    if (!cJSON_IsString(value) || !value->valuestring[0] || strlen(value->valuestring)>=sizeof(token)) goto done;
    memcpy(token,value->valuestring,strlen(value->valuestring)); dispose(response); response=NULL;
    request=cJSON_CreateObject(); if (!request) goto done;
    *error="SwitchBot account region unavailable; retry later";
    response=post("https://account.api.switchbot.net/account/api/v1/user/userinfo",request,token);
    value=cJSON_GetObjectItemCaseSensitive(response,"botRegion");
    if (!cJSON_IsString(value) || !value->valuestring[0] || strlen(value->valuestring)>=sizeof(region)) goto done;
    for (size_t i=0;i<strlen(value->valuestring);i++)
        if (value->valuestring[i]<'a' || value->valuestring[i]>'z') goto done;
    memcpy(region,value->valuestring,strlen(value->valuestring)); dispose(response); response=NULL;
    for (size_t i=0;i<6;i++) snprintf(compact_mac+2*i,3,"%02X",mac[5-i]);
    cJSON_AddStringToObject(request,"device_mac",compact_mac); cJSON_AddStringToObject(request,"keyType","user");
    snprintf(url,sizeof(url),"https://wonderlabs.%s.api.switchbot.net/wonder/keys/v1/communicate",region);
    *error="Communication key unavailable; this Touch must belong to the SwitchBot account";
    response=post(url,request,token);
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
    skac_crypto_zero(token,sizeof(token));
    if (result!=ESP_OK) { skac_crypto_zero(key,16); *slot=0; }
    return result;
}
