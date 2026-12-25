// SPDX-License-Identifier: GPL-3.0-only
#include "auth_manager.h"
#include "skac_crypto.h"
#include "nvs.h"
#include "freertos/semphr.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// Actual adapted BBB auth + actual crypto/cJSON. Only NVS and semaphore are
// single-thread test doubles; no native NVS/power-loss/concurrency claim.
static bool exists,fail_commit;
static char enabled[4],user[33],hash[65];
static const char *fail_key; // the save stops before this value is stored
SemaphoreHandle_t xSemaphoreCreateMutex(void){return &exists;}
int xSemaphoreTake(SemaphoreHandle_t s,uint32_t wait){(void)s;(void)wait;return 1;}
int xSemaphoreGive(SemaphoreHandle_t s){(void)s;return 1;}
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *out){assert(!strcmp(name,"http_auth"));*out=1;if(!exists&&mode==NVS_READONLY)return ESP_ERR_NVS_NOT_FOUND;exists=true;return ESP_OK;}
static char *entry(const char *key){if(!strcmp(key,"enabled"))return enabled;if(!strcmp(key,"user"))return user;assert(!strcmp(key,"pass_sha"));return hash;}
esp_err_t nvs_get_str(nvs_handle_t h,const char *key,char *out,size_t *n){(void)h;const char *v=entry(key);if(!*v)return ESP_ERR_NVS_NOT_FOUND;if(strlen(v)+1>*n)return ESP_FAIL;strcpy(out,v);*n=strlen(v)+1;return ESP_OK;}
esp_err_t nvs_set_str(nvs_handle_t h,const char *key,const char *v){(void)h;if(fail_key&&!strcmp(key,fail_key))return ESP_FAIL;strcpy(entry(key),v);return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){(void)h;return fail_commit?ESP_FAIL:ESP_OK;}
void nvs_close(nvs_handle_t h){(void)h;}
int main(int argc,char **argv){assert(argc==2);assert(skac_crypto_init()==SKAC_OK);if(!strcmp(argv[1],"partial")){exists=true;strcpy(enabled,"1");auth_manager_init();assert(auth_manager_status()!=ESP_OK&&!auth_manager_setup_allowed()&&!auth_manager_verify_credentials("user","password"));puts("partial configured auth stays closed");return 0;}auth_manager_init();assert(auth_manager_status()==ESP_OK&&auth_manager_setup_allowed()&&!auth_manager_is_enabled());const char *error=NULL;cJSON *o=cJSON_Parse("{\"enabled\":true,\"username\":\"user\",\"password\":\"password\"}");assert(o);if(!strcmp(argv[1],"write-fail")){fail_commit=true;assert(auth_manager_config_update_from_json(o,&error)!=ESP_OK&&!auth_manager_is_enabled());cJSON_Delete(o);return 0;}
    if(!strcmp(argv[1],"interrupted")){
        // Enabling: login must not be stored as on before the password is.
        const char *const keys[]={"user","pass_sha","enabled"};
        for(size_t i=0;i<3;i++){fail_key=keys[i];assert(auth_manager_config_update_from_json(o,&error)!=ESP_OK&&enabled[0]!='1');}
        fail_key=NULL;assert(auth_manager_config_update_from_json(o,&error)==ESP_OK&&enabled[0]=='1'&&hash[0]);cJSON_Delete(o);
        // Disabling while clearing the password: login must already be stored as off.
        o=cJSON_Parse("{\"enabled\":false,\"password\":\"\"}");fail_key="user";
        assert(auth_manager_config_update_from_json(o,&error)!=ESP_OK&&enabled[0]=='0');cJSON_Delete(o);
        puts("interrupted auth saves never leave login on without a password");return 0;
    }
    assert(!strcmp(argv[1],"roundtrip"));assert(auth_manager_config_update_from_json(o,&error)==ESP_OK);cJSON_Delete(o);assert(!auth_manager_setup_allowed()&&auth_manager_is_enabled());assert(auth_manager_verify_credentials("user","password"));assert(!auth_manager_verify_credentials("user","wrong")&&!auth_manager_verify_credentials("wrong","password"));o=cJSON_CreateObject();assert(auth_manager_backup_export(o));char *exported=cJSON_PrintUnformatted(o);assert(exported&&!strstr(exported,"password_sha256")&&!strstr(exported,hash));free(exported);cJSON_Delete(o);o=cJSON_Parse("{\"enabled\":false}");assert(auth_manager_config_update_from_json(o,&error)==ESP_OK&&!auth_manager_is_enabled());cJSON_Delete(o);puts("BBB auth verification/disable/export checks passed with real SHA256");}
