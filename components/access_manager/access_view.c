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
cJSON *access_output_array_json(const access_output_snapshot_t *state,uint64_t now)
{
    if(!state || state->count>SKAC_MAX_OUTPUTS)return NULL;
    cJSON *array=cJSON_CreateArray();
    if(!array)return NULL;
    for(size_t i=0;i<state->count;i++){
        cJSON *row=cJSON_CreateObject();
        if(!row || !cJSON_AddItemToArray(array,row)){cJSON_Delete(row);goto failed;}
        const uint64_t deadline=state->outputs[i].pulse_deadline_ms;
        const bool known=state->outputs[i].driven && !state->outputs[i].uncertain;
        if(!cJSON_AddStringToObject(row,"name",state->outputs[i].name) ||
           !cJSON_AddNumberToObject(row,"gpio",state->outputs[i].gpio) ||
           !cJSON_AddBoolToObject(row,"active_low",state->outputs[i].active_low) ||
           !cJSON_AddBoolToObject(row,"enabled",!state->outputs[i].disabled) ||
           !cJSON_AddBoolToObject(row,"logical_on",state->outputs[i].active) ||
           !cJSON_AddBoolToObject(row,"command_known",known) ||
           !(known?cJSON_AddBoolToObject(row,"commanded_high",state->outputs[i].active!=state->outputs[i].active_low):cJSON_AddNullToObject(row,"commanded_high")) ||
           !cJSON_AddBoolToObject(row,"fault",state->fault || state->outputs[i].uncertain) ||
           !cJSON_AddBoolToObject(row,"pulse_active",deadline!=0) ||
           !cJSON_AddNumberToObject(row,"pulse_remaining_ms",(double)(deadline>now?deadline-now:0)))goto failed;
    }
    return array;
failed:
    cJSON_Delete(array);return NULL;
}
cJSON *access_output_snapshot_json(const access_output_snapshot_t *state,uint64_t now)
{
    if(!state)return NULL;
    cJSON *root=cJSON_CreateObject(),*outputs=access_output_array_json(state,now);
    if(!root || !outputs){cJSON_Delete(root);cJSON_Delete(outputs);return NULL;}
    if(!cJSON_AddItemToObject(root,"outputs",outputs)){cJSON_Delete(outputs);cJSON_Delete(root);return NULL;}
    char boot[17];snprintf(boot,sizeof(boot),"%016llx",(unsigned long long)state->boot_id);
    if(!cJSON_AddStringToObject(root,"boot_id",boot) ||
       !cJSON_AddNumberToObject(root,"revision",state->revision) ||
       !cJSON_AddNumberToObject(root,"uptime_ms",(double)now) ||
       !cJSON_AddBoolToObject(root,"armed",state->armed) ||
       !cJSON_AddBoolToObject(root,"fault",state->fault) ||
       !cJSON_AddBoolToObject(root,"updating",state->updating)){cJSON_Delete(root);return NULL;}
    return root;
}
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
        if(status && ((!cJSON_HasObjectItem(status,"uptime_ms") && !cJSON_AddNumberToObject(status,"uptime_ms",(double)(esp_timer_get_time()/1000))) ||
                      (!cJSON_HasObjectItem(status,"mqtt_status") && !cJSON_AddStringToObject(status,"mqtt_status",mqtt_status_str(mqtt_get_status()))))){cJSON_Delete(status);status=NULL;}
        char *body=status?cJSON_PrintUnformatted(status):NULL;
        if(ok)ok=body&&emit(write,ctx,body);
        cJSON_Delete(status);cJSON_free(body);
        if(ok)ok=emit(write,ctx,",\"available_gpio\":[");
        skac_hardware_policy_t policy=skac_hardware_native_policy(snapshot->board.gpio,snapshot->board.reserved_gpio,snapshot->board.configured);
        comma=false;
        // Every declared pin remains visible. Only the template's reserved pins
        // and its assigned roles are removed from relay choices, not a board blacklist.
        uint64_t candidates=snapshot->board.gpio & ~snapshot->board.reserved_gpio;
        if(snapshot->hardware.led_gpio>=0)candidates&=~(UINT64_C(1)<<snapshot->hardware.led_gpio);
        if(snapshot->hardware.button_gpio>=0)candidates&=~(UINT64_C(1)<<snapshot->hardware.button_gpio);
        for(unsigned pin=0;ok&&pin<64;pin++)if(candidates&(UINT64_C(1)<<pin)){
            char number[8];snprintf(number,sizeof(number),"%s%u",comma?",":"",pin);ok=emit(write,ctx,number);comma=true;
        }
        if(ok)ok=emit(write,ctx,"],\"gpio_unavailable\":[");
        comma=false;
        for(unsigned pin=0;ok&&pin<64;pin++)if(candidates&(UINT64_C(1)<<pin)){
            const uint64_t bit=UINT64_C(1)<<pin;
            const char *reason=!(policy.valid_gpio_mask&bit)?"Not present on this chip":
                (policy.platform_reserved_mask&bit)?"In use by flash, PSRAM or an active peripheral":
                !(policy.output_gpio_mask&bit)?"Input-only GPIO":NULL;
            if(reason){char row[160];snprintf(row,sizeof(row),"%s{\"gpio\":%u,\"reason\":\"%s\"}",comma?",":"",pin,reason);ok=emit(write,ctx,row);comma=true;}
        }
        if(ok)ok=emit(write,ctx,"]}");
    }
    free(snapshot);return ok;
}
