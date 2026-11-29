// SPDX-License-Identifier: GPL-3.0-only
#include "access_view.h"
#include "access_manager.h"
#include "skac_hardware.h"
#include "mqtt_manager.h"
#include "esp_timer.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static bool emit(access_json_callback_t write,void *ctx,const char *s){return write(s,strlen(s),ctx);}
bool access_view_write(access_json_callback_t write,void *ctx,bool config_only)
{
    access_settings_t *snapshot=malloc(sizeof(*snapshot));
    if(!snapshot)return false;
    if(!access_manager_snapshot(snapshot)){free(snapshot);return false;}
    bool ok=(config_only||emit(write,ctx,"{\"config\":"))&&access_json_write(snapshot,write,ctx);
    if(ok&&!config_only){
        ok=emit(write,ctx,",\"observations\":[");
        access_observed_t observed;bool comma=false;
        for(size_t i=0;ok&&i<SKAC_MAX_CREDENTIALS&&access_manager_observed_at(i,&observed);i++){
            bool bound=false;for(size_t d=0;d<snapshot->device_count;d++)if(snapshot->devices[d].id==observed.keypad&&snapshot->devices[d].generation==observed.generation)bound=true;
            if(!bound)continue;
            char mac[18],row[384];access_device_text(observed.keypad,mac);
            const char *method=observed.method==1?"PIN":observed.method==2?"NFC":observed.method==3?"Fingerprint":"Lock";
            const int size=snprintf(row,sizeof(row),"%s{\"keypad\":\"%s\",\"generation\":%lu,\"method\":\"%s\",\"reference\":%lu,\"last_event\":%.0f,\"last_seen_ms\":%.0f,\"action_failed\":%s}",comma?",":"",mac,(unsigned long)observed.generation,method,(unsigned long)observed.reference,(double)observed.sequence,(double)observed.seen,observed.failed?"true":"false");
            ok=size>0&&(size_t)size<sizeof(row)&&write(row,(size_t)size,ctx);comma=true;
        }
        if(ok)ok=emit(write,ctx,"],\"status\":");
        cJSON *status=ok?access_manager_status_export():NULL;
        if(status&&(!cJSON_AddNumberToObject(status,"uptime_ms",(double)(esp_timer_get_time()/1000))||!cJSON_AddStringToObject(status,"mqtt_status",mqtt_status_str(mqtt_get_status())))){cJSON_Delete(status);status=NULL;}
        char *body=status?cJSON_PrintUnformatted(status):NULL;
        if(ok)ok=body&&emit(write,ctx,body);
        cJSON_Delete(status);cJSON_free(body);
        if(ok)ok=emit(write,ctx,",\"available_gpio\":[");
        skac_hardware_policy_t policy=skac_hardware_native_policy(snapshot->board.gpio,snapshot->board.reserved_gpio,snapshot->board.configured);
        comma=false;
        for(unsigned pin=0;ok&&pin<64;pin++)if(policy.output_gpio_mask&(UINT64_C(1)<<pin)){
            skac_config_t test;skac_config_defaults(snapshot->hardware.target,&test);test.generation=1;test.output_count=1;test.outputs[0]=(skac_output_t){.gpio=(int8_t)pin,.mode=SKAC_OUTPUT_PULSE,.pulse_ms=1000,.name="Capability check"};
            if(skac_hardware_validate(&test,&policy,NULL)==SKAC_OK){char number[8];snprintf(number,sizeof(number),"%s%u",comma?",":"",pin);ok=emit(write,ctx,number);comma=true;}
        }
        if(ok)ok=emit(write,ctx,"],\"available_input_gpio\":[");
        comma=false;
        for(unsigned pin=0;ok&&pin<64;pin++)if(policy.valid_gpio_mask&(UINT64_C(1)<<pin)){
            skac_config_t test;skac_config_defaults(snapshot->hardware.target,&test);test.button_gpio=(int8_t)pin;
            if(skac_hardware_validate(&test,&policy,NULL)==SKAC_OK){char number[8];snprintf(number,sizeof(number),"%s%u",comma?",":"",pin);ok=emit(write,ctx,number);comma=true;}
        }
        if(ok)ok=emit(write,ctx,"]}");
    }
    free(snapshot);return ok;
}
