// SPDX-License-Identifier: GPL-3.0-only
// Real bounded client/JSON, fake transport/server. No live account or TLS proof.
#include "touch_cloud.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "freertos/task.h"
#include <time.h>
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *scenario;
static unsigned calls;
static unsigned json_live_allocations;
struct mock_client {const char *response; size_t offset; char request[512]; size_t length;};
static struct mock_client client;
static char device_list[8192];
static bool tls_live;
static int tls_gate;
bool access_tls_acquire(unsigned wait_ms){(void)wait_ms;assert(tls_gate==0&&!tls_live);++tls_gate;return true;}
void access_tls_release(void){assert(tls_gate==1&&!tls_live);--tls_gate;}
static void gate_balanced(void){assert(tls_gate==0);}
static void *json_malloc(size_t size){if(tls_live && !strcmp(scenario,"devices-memory") && size>4096)return NULL;void *memory=malloc(size);if(memory)++json_live_allocations;return memory;}
static void json_free(void *memory){if(memory){assert(json_live_allocations);--json_live_allocations;}free(memory);}
int esp_crt_bundle_attach(void *configuration){(void)configuration;return 0;}
static time_t clock_now=1700000001;
static unsigned clock_waits;
time_t time(time_t *out){if(out)*out=clock_now;return clock_now;}
void vTaskDelay(unsigned ticks)
{
    assert(ticks==250);
    if(++clock_waits==2 && !strcmp(scenario,"clock-recovered"))clock_now=1700000001;
}
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *configuration)
{
    assert(configuration->crt_bundle_attach==esp_crt_bundle_attach && configuration->disable_auto_redirect);
    assert(configuration->timeout_ms==8000);
    // At TLS initialization only the serialized HTTP body may remain. Its
    // cJSON source tree (including the account password) must already be freed.
    assert(json_live_allocations==1);
    memset(&client,0,sizeof(client)); ++calls;tls_live=true;
    if (calls==1) {
        assert(!strcmp(configuration->url,"https://account.api.switchbot.net/account/api/v1/user/login"));
        client.response=!strcmp(scenario,"login") ? "{\"statusCode\":190,\"body\":{}}" :
            "{\"statusCode\":100,\"body\":{\"access_token\":\"public-fixture-token\"}}";
    } else if (calls==2) {
        assert(!strcmp(configuration->url,"https://account.api.switchbot.net/account/api/v1/user/userinfo"));
        client.response=!strcmp(scenario,"region") ? "{\"statusCode\":100,\"body\":{\"botRegion\":\"us/@bad\"}}" :
            "{\"statusCode\":100,\"body\":{\"botRegion\":\"us\"}}";
    } else {
        assert(calls==3);
        if(!strncmp(scenario,"devices",7)) {
            assert(!strcmp(configuration->url,"https://wonderlabs.us.api.switchbot.net/wonder/device/v3/getdevice"));
            if(!strcmp(scenario,"devices-api"))client.response="{\"statusCode\":190,\"body\":{\"private\":\"must-not-appear-in-error\"}}";
            else if(!strcmp(scenario,"devices-memory")){
                strcpy(device_list,"{\"statusCode\":100,\"body\":{\"Items\":[{\"device_mac\":\"060504030201\",\"device_name\":\"Front Door\",\"metadata\":\"");
                size_t n=strlen(device_list);memset(device_list+n,'x',6000);device_list[n+6000]=0;strcat(device_list,"\"}]}}");client.response=device_list;
            }
            else if(!strcmp(scenario,"devices-empty"))client.response="{\"statusCode\":100,\"body\":{\"Items\":[]}}";
            else if(!strcmp(scenario,"devices-malformed"))client.response="{\"statusCode\":100,\"body\":{\"Items\":{}}}";
            else if(!strcmp(scenario,"devices-limit")){
                strcpy(device_list,"{\"statusCode\":100,\"body\":{\"Items\":[");
                for(unsigned i=0;i<33;i++){char entry[128];snprintf(entry,sizeof(entry),"%s{\"device_mac\":\"0605040302%02X\",\"device_name\":\"Public device %u\"}",i?",":"",i,i);strcat(device_list,entry);}strcat(device_list,"]}}");client.response=device_list;
            }else client.response="{\"statusCode\":100,\"body\":{\"Items\":[{\"device_mac\":\"06:05:04:03:02:01\",\"device_name\":\"Front Door\"},{\"device_mac\":\"not-a-mac\",\"device_name\":\"Ignored\"}]}}";
        }else{
            assert(!strcmp(configuration->url,"https://wonderlabs.us.api.switchbot.net/wonder/keys/v1/communicate"));
            client.response=!strcmp(scenario,"key") ? "{\"statusCode\":100,\"body\":{\"communicationKey\":{\"keyId\":\"88\",\"key\":\"invalid\"}}}" :
                "{\"statusCode\":100,\"body\":{\"communicationKey\":{\"keyId\":\"88\",\"key\":\"01000000000000000000000000000000\"}}}";
        }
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
    if(calls==3){if(!strncmp(scenario,"devices",7))assert(!strcmp(cJSON_GetObjectItemCaseSensitive(request,"required_type")->valuestring,"All"));else assert(!strcmp(cJSON_GetObjectItemCaseSensitive(request,"device_mac")->valuestring,"060504030201"));}
    cJSON_Delete(request);
    return !strcmp(scenario,"oversize") ? 8193 : (!strcmp(scenario,"devices-oversize") && calls==3) ? 65536 : (!strcmp(scenario,"devices-truncated") && calls==3) ? (int64_t)strlen(handle->response)+1 : !strcmp(scenario,"chunked-prefetched") ? 0 : (int64_t)strlen(handle->response);
}
int esp_http_client_get_status_code(esp_http_client_handle_t handle){(void)handle;return !strcmp(scenario,"redirect")?302:200;}
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t handle)
{
    // IDF counts transport/parser completion separately from unread cached body.
    // Small responses may be fully received by fetch_headers(), before read().
    if ((!strcmp(scenario,"prefetched-profile") && calls==2) ||
        !strcmp(scenario,"prefetched-all") || !strcmp(scenario,"chunked-prefetched")) return true;
    return handle->offset==strlen(handle->response);
}
int esp_http_client_read(esp_http_client_handle_t handle,char *out,int length)
{
    if(!strcmp(scenario,"timeout"))return -1;
    size_t amount=strlen(handle->response)-handle->offset;
    if(amount>(size_t)length)amount=(size_t)length;
    if(amount>7)amount=7; // Exercise fragmented HTTP body reads.
    memcpy(out,handle->response+handle->offset,amount);handle->offset+=amount;return (int)amount;
}
esp_err_t esp_http_client_close(esp_http_client_handle_t handle){(void)handle;return ESP_OK;}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t handle){(void)handle;tls_live=false;return ESP_OK;}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];atexit(gate_balanced);cJSON_Hooks hooks={json_malloc,json_free};cJSON_InitHooks(&hooks);
    if(!strncmp(scenario,"clock-",6)){
        clock_now=0;
        touch_cloud_session_t session;
        const char *error=NULL;
        const esp_err_t result=touch_cloud_login("fixture@example.invalid","public-fixture",&session,&error);
        if(!strcmp(scenario,"clock-recovered")){
            assert(result==ESP_OK && calls==2 && clock_waits==2);
        }else{
            assert(result!=ESP_OK && calls==0 && clock_waits==40 && strstr(error,"NTP"));
        }
        return 0;
    }
    if(!strcmp(scenario,"invalid-inputs")){
        const char *error=NULL;touch_cloud_session_t session;touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX];size_t count=7;
        assert(touch_cloud_login(NULL,"public-fixture",&session,&error)==ESP_ERR_INVALID_ARG);
        assert(touch_cloud_devices(NULL,devices,&count,&error)==ESP_ERR_INVALID_STATE&&count==0);
        assert(touch_cloud_devices(&session,NULL,&count,&error)==ESP_ERR_INVALID_ARG&&count==0);
        puts("PASS invalid account lifecycle inputs are rejected safely");return 0;
    }
    if(!strncmp(scenario,"devices",7)){
        touch_cloud_session_t session;const char *error=NULL;
        assert(touch_cloud_login("fixture@example.invalid","public-fixture",&session,&error)==ESP_OK);
        touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX];size_t count=99;
        esp_err_t result=touch_cloud_devices(&session,devices,&count,&error);
        if(!strcmp(scenario,"devices") || !strcmp(scenario,"devices-memory")){uint8_t expected[6]={1,2,3,4,5,6};assert(result==ESP_OK&&count==1&&!strcmp(devices[0].name,"Front Door")&&!memcmp(devices[0].mac,expected,6));}
        else if(!strcmp(scenario,"devices-empty"))assert(result==ESP_OK&&count==0);
        else {
            assert(result!=ESP_OK&&count==0&&error);
            assert(!strstr(error,"must-not-appear-in-error") && !strstr(error,"public-fixture-token"));
            if(!strcmp(scenario,"devices-api"))assert(strstr(error,"API 190"));
            if(!strcmp(scenario,"devices-oversize"))assert(strstr(error,"size limit")&&strstr(error,"65536"));
            if(!strcmp(scenario,"devices-truncated"))assert(strstr(error,"incomplete"));
        }
        puts("PASS named account device schema, MAC parsing and limits; fake transport only");return 0;
    }
    uint8_t key[16], slot=255, mac[6]={1,2,3,4,5,6}; const char *error=NULL;memset(key,0xa5,16);
    const esp_err_t result=touch_cloud_key("fixture@example.invalid","public-fixture",mac,key,&slot,&error);
    uint8_t expected[16]={0};
    if(!strcmp(scenario,"success") || !strncmp(scenario,"prefetched",10) || !strcmp(scenario,"chunked-prefetched")){expected[0]=1;assert(result==ESP_OK && !error && slot==0x88 && calls==3);}
    else assert(result!=ESP_OK && error && slot==0);
    assert(!memcmp(key,expected,16));
    puts("PASS Touch account schema/limits/error cleanup with fake transport; no real cloud claim");
    return 0;
}
