// SPDX-License-Identifier: GPL-3.0-only
#include "access_json.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {char *data;size_t capacity,used,calls,fail_at,largest;} sink_t;
static bool collect(const char *data,size_t n,void *context)
{
    sink_t *sink=context;++sink->calls;
    if(sink->calls==sink->fail_at)return false;
    assert(n && n<=64 && sink->used+n<sink->capacity);
    memcpy(sink->data+sink->used,data,n);sink->used+=n;sink->data[sink->used]=0;
    if(n>sink->largest)sink->largest=n;
    return true;
}
static access_settings_t settings;
static sink_t new_sink(void)
{
    sink_t sink={.capacity=131072};sink.data=malloc(sink.capacity);assert(sink.data);sink.data[0]=0;return sink;
}
static size_t compare_export(void)
{
    sink_t sink=new_sink();
    assert(access_json_write(&settings,collect,&sink,false));
    cJSON *actual=cJSON_Parse(sink.data),*expected=access_settings_export(&settings);
    assert(actual && expected && cJSON_Compare(actual,expected,true));
    cJSON_Delete(expected);cJSON_Delete(actual);
    const size_t calls=sink.calls;free(sink.data);return calls;
}
static void populated(void)
{
    access_settings_init(&settings,SKAC_TARGET_ESP32C3);
    settings.board.configured=true;strcpy(settings.board.name,"Board è \"public\"");
    settings.board.gpio=(UINT64_C(1)<<3)|(UINT64_C(1)<<10)|(UINT64_C(1)<<23);
    settings.hardware.led_gpio=23;settings.hardware.led_active_low=true;
    settings.hardware.button_gpio=-1;settings.hardware.button_active_low=false;
    settings.hardware.output_count=settings.core.policy.output_count=2;
    settings.hardware.outputs[0]=(skac_output_t){.gpio=3,.active_low=true,.name="Gate è"};
    settings.hardware.outputs[1]=(skac_output_t){.gpio=10,.disabled=true,.name="Auxiliary"};
    settings.device_count=SKAC_MAX_KEYPADS;
    for(size_t i=0;i<SKAC_MAX_KEYPADS;i++){
        settings.devices[i].id=UINT64_C(0xc00000000001)+i;
        settings.devices[i].generation=(uint32_t)i+1;
    }
    settings.core.policy.action_count=SKAC_MAX_ACTIONS;
    for(size_t i=0;i<SKAC_MAX_ACTIONS;i++){
        settings.core.policy.actions[i]=(skac_action_t){.id=(uint32_t)i+1,.kind=SKAC_ACTION_MQTT,.mqtt_reference=(uint16_t)(i+1),.disabled=i%7==0};
        snprintf(settings.actions[i].name,sizeof(settings.actions[i].name),"Action %zu è",i+1);
        snprintf(settings.actions[i].topic,sizeof(settings.actions[i].topic),"public/action/%zu",i+1);
        strcpy(settings.actions[i].payload,"public fixture");
    }
    settings.core.policy.actions[0].kind=SKAC_ACTION_PULSE;settings.core.policy.actions[0].mqtt_reference=0;settings.core.policy.actions[0].pulse_ms=750;
    settings.core.policy.actions[1].kind=SKAC_ACTION_SET_INACTIVE;settings.core.policy.actions[1].output_index=1;settings.core.policy.actions[1].mqtt_reference=0;
    settings.core.policy.credential_count=SKAC_MAX_CREDENTIALS;
    // Personal capacity, then each keypad's Lock button (method NONE).
    for(size_t i=0;i<SKAC_MAX_CREDENTIALS;i++){
        const bool lock=i>=SKAC_CREDENTIAL_CAPACITY;
        const access_device_t *d=&settings.devices[lock?i-SKAC_CREDENTIAL_CAPACITY:i%SKAC_MAX_KEYPADS];
        skac_credential_t *c=&settings.core.policy.credentials[i];
        *c=(skac_credential_t){.id=(uint32_t)i+1,.key={.keypad=d->id,.pairing_generation=d->generation,
            .method=lock?SKAC_METHOD_NONE:(skac_method_t)(i%3+1),.device_reference=lock?0:(uint32_t)i+1000},.enabled=i%5!=0};
        if(lock)snprintf(c->label,sizeof(c->label),"Lock %zu è",i-SKAC_CREDENTIAL_CAPACITY);
        else snprintf(c->label,sizeof(c->label),"Credential %zu è \"public\"",i+1);
        c->profile=(uint8_t)(i%(SKAC_PROFILES+1)); // 0: no profile
    }
    // Every profile slot, mixed conditions and schedules, and Default access
    // on, off with a kept filter, or absent.
    settings.core.policy.schedules[2]=(skac_schedule_t){.name="Night \"è\"",.window_count=1,
        .windows={{.days=0x7f,.start=1320,.end=360}}};
    for(size_t i=0;i<SKAC_PROFILES;i++){
        skac_profile_t *p=&settings.core.policy.profiles[i];
        snprintf(p->name,sizeof(p->name),"Profile %zu è \"x\"",i+1);
        p->action_count=(uint8_t)(i%(SKAC_RULE_ACTIONS+1));
        for(size_t a=0;a<p->action_count;a++){p->action_ids[a]=(uint32_t)(i+a)%SKAC_MAX_ACTIONS+1;p->conditions|=(uint8_t)(((i+a)%3)<<(2*a));}
        p->schedule=i%2?3:0;
    }
    settings.core.policy.defaults[0]=(skac_default_access_t){settings.devices[0].id,5,SKAC_DEFAULT_METHODS};
    settings.core.policy.defaults[2]=(skac_default_access_t){settings.devices[2].id,0,SKAC_METHOD_BIT(SKAC_METHOD_NFC)};
    assert(access_settings_validate(&settings)==SKAC_OK);
}
static void *reject_allocation(size_t n){(void)n;return NULL;}
static void ignore_free(void *p){(void)p;}
int main(void)
{
    access_settings_init(&settings,SKAC_TARGET_ESP32);compare_export();
    access_settings_init(&settings,SKAC_TARGET_ESP32S3);
    settings.board.configured=true;strcpy(settings.board.name,"S3 fixture");
    settings.board.gpio=UINT64_C(1)<<40;
    settings.hardware.output_count=settings.core.policy.output_count=1;
    settings.hardware.outputs[0]=(skac_output_t){.gpio=40,.name="S3 output"};
    assert(access_settings_validate(&settings)==SKAC_OK);
    compare_export();
    populated();const size_t calls=compare_export();
    // Serialize every JSON control escape, literal slash, quotes, backslashes,
    // UTF-8 and high mask bits exactly as the established export does.
    strcpy(settings.actions[31].payload,"\b\f\n\r\t\001\037/\"\\ è 世界");
    settings.board.reserved_gpio=UINT64_C(1)<<63;
    settings.hardware.generation=UINT64_MAX;
    settings.core.policy.credentials[127].key.pairing_generation=UINT64_MAX;
    compare_export();
    memset(settings.actions[30].payload,'x',sizeof(settings.actions[30].payload)-1);
    settings.actions[30].payload[sizeof(settings.actions[30].payload)-1]=0;
    compare_export();
    // The writer needs neither cJSON nodes nor its string-printer allocations.
    sink_t sink=new_sink();cJSON_Hooks hooks={reject_allocation,ignore_free};cJSON_InitHooks(&hooks);
    assert(access_json_write(&settings,collect,&sink,false));cJSON_InitHooks(NULL);free(sink.data);
    // Every callback boundary propagates failure without another callback.
    populated();
    sink=new_sink();
    for(size_t i=1;i<=calls;i++){
        sink.used=0;sink.calls=0;sink.fail_at=i;sink.data[0]=0;
        assert(!access_json_write(&settings,collect,&sink,false));assert(sink.calls==i);
    }
    sink.fail_at=0;sink.used=sink.calls=0;
    assert(access_json_write(&settings,collect,&sink,false));
    printf("Streaming full profile=%zu bytes, largest callback=%zu bytes, no writer allocation\n",sink.used,sink.largest);
    free(sink.data);
    assert(!access_json_write(NULL,collect,NULL,false));assert(!access_json_write(&settings,NULL,NULL,false));
    settings.core.policy.profiles[3].action_count=SKAC_RULE_ACTIONS+1;assert(!access_json_write(&settings,collect,NULL,false));
    populated();memset(settings.board.name,'x',sizeof(settings.board.name));sink=new_sink();
    assert(!access_json_write(&settings,collect,&sink,false));free(sink.data);
    puts("PASS streaming access JSON: full schema equivalence, source-scoped Lock, disabled actions, escaping and callback failures");
    return 0;
}
