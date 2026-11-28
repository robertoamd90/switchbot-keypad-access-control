// SPDX-License-Identifier: GPL-3.0-only
// Real bounded client/JSON, fake transport/server. No live account or TLS proof.
#include "touch_cloud.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_netif_sntp.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *scenario;
static unsigned calls;
struct mock_client {const char *response; size_t offset; char request[512]; size_t length;};
static struct mock_client client;
int esp_crt_bundle_attach(void *configuration){(void)configuration;return 0;}
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *configuration){assert(configuration->server);return ESP_OK;}
esp_err_t esp_netif_sntp_sync_wait(unsigned timeout){(void)timeout;return ESP_OK;}
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *configuration)
{
    assert(configuration->crt_bundle_attach==esp_crt_bundle_attach && configuration->disable_auto_redirect);
    assert(configuration->timeout_ms==8000);
    memset(&client,0,sizeof(client)); ++calls;
    if (calls==1) {
        assert(!strcmp(configuration->url,"https://account.api.switchbot.net/account/api/v1/user/login"));
        client.response=!strcmp(scenario,"login") ? "{\"statusCode\":190,\"body\":{}}" :
            "{\"statusCode\":100,\"body\":{\"access_token\":\"public-fixture-token\"}}";
    } else if (calls==2) {
        assert(!strcmp(configuration->url,"https://account.api.switchbot.net/account/api/v1/user/userinfo"));
        client.response=!strcmp(scenario,"region") ? "{\"statusCode\":100,\"body\":{\"botRegion\":\"us/@bad\"}}" :
            "{\"statusCode\":100,\"body\":{\"botRegion\":\"us\"}}";
    } else {
        assert(calls==3 && !strcmp(configuration->url,"https://wonderlabs.us.api.switchbot.net/wonder/keys/v1/communicate"));
        client.response=!strcmp(scenario,"key") ? "{\"statusCode\":100,\"body\":{\"communicationKey\":{\"keyId\":\"88\",\"key\":\"invalid\"}}}" :
            "{\"statusCode\":100,\"body\":{\"communicationKey\":{\"keyId\":\"88\",\"key\":\"01000000000000000000000000000000\"}}}";
    }
    return &client;
}
esp_err_t esp_http_client_set_header(esp_http_client_handle_t handle,const char *name,const char *value)
{(void)handle;if(!strcmp(name,"authorization"))assert(!strcmp(value,"public-fixture-token"));return ESP_OK;}
esp_err_t esp_http_client_open(esp_http_client_handle_t handle,int length){assert(handle==&client && length>0 && length<512);return ESP_OK;}
int esp_http_client_write(esp_http_client_handle_t handle,const char *data,int length)
{assert(length>0 && handle->length+(size_t)length<sizeof(handle->request));memcpy(handle->request+handle->length,data,(size_t)length);handle->length+=(size_t)length;return length;}
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t handle)
{
    cJSON *request=cJSON_Parse(handle->request); assert(request);
    if(calls==1)assert(cJSON_IsString(cJSON_GetObjectItemCaseSensitive(request,"password")));
    if(calls==3)assert(!strcmp(cJSON_GetObjectItemCaseSensitive(request,"device_mac")->valuestring,"060504030201"));
    cJSON_Delete(request);
    return !strcmp(scenario,"oversize") ? 8193 : (int64_t)strlen(handle->response);
}
int esp_http_client_get_status_code(esp_http_client_handle_t handle){(void)handle;return !strcmp(scenario,"redirect")?302:200;}
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t handle){return handle->offset==strlen(handle->response);}
int esp_http_client_read(esp_http_client_handle_t handle,char *out,int length)
{
    if(!strcmp(scenario,"timeout"))return -1;
    size_t amount=strlen(handle->response)-handle->offset;
    if(amount>(size_t)length)amount=(size_t)length;
    if(amount>7)amount=7; // Exercise fragmented HTTP body reads.
    memcpy(out,handle->response+handle->offset,amount);handle->offset+=amount;return (int)amount;
}
esp_err_t esp_http_client_close(esp_http_client_handle_t handle){(void)handle;return ESP_OK;}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t handle){(void)handle;return ESP_OK;}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];
    uint8_t key[16], slot=255, mac[6]={1,2,3,4,5,6}; const char *error=NULL;memset(key,0xa5,16);
    const esp_err_t result=touch_cloud_key("fixture@example.invalid","public-fixture",mac,key,&slot,&error);
    uint8_t expected[16]={0};
    if(!strcmp(scenario,"success")){expected[0]=1;assert(result==ESP_OK && !error && slot==0x88 && calls==3);}
    else assert(result!=ESP_OK && error && slot==0);
    assert(!memcmp(key,expected,16));
    puts("PASS Touch account schema/limits/error cleanup with fake transport; no real cloud claim");
    return 0;
}
