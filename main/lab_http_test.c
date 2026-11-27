// SPDX-License-Identifier: GPL-3.0-only
// Isolated developer regression image only, never compiled into normal firmware.
// Uses public synthetic credentials, actual HTTP/base64/hash/NVS and real reboot.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "lwip/sockets.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "auth_manager.h"

static int request(const char *method,const char *uri,const char *body,bool authorized)
{
    char wire[1024],response[4096];
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_IP);
    if(fd<0)return -1;
    struct timeval timeout={.tv_sec=5};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    struct sockaddr_in address={.sin_family=AF_INET,.sin_port=htons(80)};
    inet_pton(AF_INET,"127.0.0.1",&address.sin_addr);
    if(connect(fd,(struct sockaddr *)&address,sizeof(address))!=0){close(fd);return -1;}
    const size_t size=body?strlen(body):0;
    int n=snprintf(wire,sizeof(wire),"%s %s HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n%sContent-Type: application/json\r\nContent-Length: %u\r\n\r\n%s",method,uri,
        authorized?"Authorization: Basic YmV0YTpiZXRhLXTDqHN0LXBhc3N3b3Jk\r\n":"",(unsigned)size,body?body:"");
    size_t sent=0;
    while(sent<(size_t)n){int count=send(fd,wire+sent,(size_t)n-sent,0);if(count<=0){close(fd);return -1;}sent+=(size_t)count;}
    size_t used=0;
    while(used<sizeof(response)-1){
        int count=recv(fd,response+used,sizeof(response)-1-used,0);
        if(count<=0)break;
        used+=(size_t)count;response[used]=0;
        char *headers=strstr(response,"\r\n\r\n"),*length=strstr(response,"Content-Length:");
        if(headers&&length){size_t expected=strtoul(length+15,NULL,10);
            if(used>=(size_t)(headers+4-response)+expected)break;}
    }
    close(fd);response[used]=0;
    int status=0;
    if(sscanf(response,"HTTP/%*s %d",&status)!=1)return -1;
    // No response/request/credential data is logged.
    return status;
}
static void require(bool condition,const char *code)
{
    if(!condition){ESP_LOGE("lab_http","FAIL %s",code);for(;;)vTaskDelay(pdMS_TO_TICKS(1000));}
    ESP_LOGI("lab_http","PASS %s",code);
}
static void test(void *unused)
{
    (void)unused;vTaskDelay(pdMS_TO_TICKS(500));
    nvs_handle_t marker;uint8_t phase=0;
    require(nvs_open("lab_http",NVS_READWRITE,&marker)==ESP_OK,"marker_open");
    esp_err_t read=nvs_get_u8(marker,"phase",&phase);
    require(read==ESP_OK||read==ESP_ERR_NVS_NOT_FOUND,"marker_read");
    nvs_handle_t inspected;
    esp_err_t opened=nvs_open("http_auth",NVS_READONLY,&inspected);
    bool persisted_enabled=false, persisted_user=false, persisted_verifier=false;
    if(opened==ESP_OK){
        char on[4]={0};size_t length=sizeof(on);
        if(nvs_get_str(inspected,"enabled",on,&length)==ESP_OK)persisted_enabled=on[0]=='1';
        length=0;persisted_user=nvs_get_str(inspected,"user",NULL,&length)==ESP_OK&&length>1;
        length=0;persisted_verifier=nvs_get_str(inspected,"pass_sha",NULL,&length)==ESP_OK&&length==65;
        nvs_close(inspected);
    }
    ESP_LOGI("lab_http","STATE reset=%d phase=%u store=%d persisted_enabled=%d user_present=%d verifier_present=%d runtime_enabled=%d status=%d",esp_reset_reason(),phase,opened,persisted_enabled,persisted_user,persisted_verifier,auth_manager_is_enabled(),auth_manager_status());
    if(phase==0){
        require(!auth_manager_is_enabled(),"authentication_default_off");
        require(request("GET","/api/status",NULL,false)==200,"anonymous_access");
        const char *bad="{\"enabled\":true,\"username\":\"beta\",\"password\":\"beta-tèst-password\",\"password_confirmation\":\"mismatch\"}";
        require(request("POST","/api/auth/config",bad,false)==400,"mismatch_rejected");
        require(!auth_manager_is_enabled(),"mismatch_did_not_enable_auth");
        const char *good="{\"enabled\":true,\"username\":\"beta\",\"password\":\"beta-tèst-password\",\"password_confirmation\":\"beta-tèst-password\"}";
        require(request("POST","/api/auth/config",good,false)==200,"explicit_enable");
        require(request("GET","/api/status",NULL,false)==401,"anonymous_denied_when_enabled");
        require(request("GET","/api/status",NULL,true)==200,"real_basic_utf8_login");
        require(nvs_set_u8(marker,"phase",1)==ESP_OK&&nvs_commit(marker)==ESP_OK,"save_reboot_phase");
        nvs_close(marker);ESP_LOGI("lab_http","REBOOT enabled_auth");vTaskDelay(pdMS_TO_TICKS(200));esp_restart();
    }else if(phase==1){
        require(auth_manager_is_enabled(),"enabled_persisted_after_reboot");
        require(request("GET","/api/status",NULL,true)==200,"real_login_after_reboot");
        require(request("POST","/api/auth/config","{\"enabled\":false}",true)==200,"explicit_disable");
        require(request("GET","/api/status",NULL,false)==200,"access_restored_without_reset");
        require(nvs_set_u8(marker,"phase",2)==ESP_OK&&nvs_commit(marker)==ESP_OK,"save_disabled_phase");
        nvs_close(marker);ESP_LOGI("lab_http","REBOOT disabled_auth");vTaskDelay(pdMS_TO_TICKS(200));esp_restart();
    }else if(phase==2){
        require(!auth_manager_is_enabled(),"disabled_persisted_after_reboot");
        require(request("GET","/api/status",NULL,false)==200,"anonymous_after_reboot");
        nvs_handle_t auth;
        require(nvs_open("http_auth",NVS_READWRITE,&auth)==ESP_OK,"test_account_cleanup_open");
        require(nvs_erase_all(auth)==ESP_OK&&nvs_commit(auth)==ESP_OK,"test_account_removed");nvs_close(auth);
        require(nvs_set_u8(marker,"phase",3)==ESP_OK&&nvs_commit(marker)==ESP_OK,"finish_marker");nvs_close(marker);
        ESP_LOGI("lab_http","COMPLETE all HTTP/auth/reboot checks passed");
    }else{nvs_close(marker);ESP_LOGI("lab_http","COMPLETE previous test run");}
    vTaskDelete(NULL);
}
void skac_lab_http_test_start(void)
{
    require(xTaskCreate(test,"lab_http",12288,NULL,5,NULL)==pdPASS,"test_task");
}
