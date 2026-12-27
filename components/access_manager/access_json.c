// SPDX-License-Identifier: GPL-3.0-only
#include "access_json.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

typedef struct { access_json_callback_t callback; void *context; } writer_t;
static bool emit(writer_t *w,const char *text,size_t n)
{
    while(n){const size_t chunk=n>64u?64u:n;if(!w->callback(text,chunk,w->context))return false;text+=chunk;n-=chunk;}
    return true;
}
static bool literal(writer_t *w,const char *text){return emit(w,text,strlen(text));}
static bool number(writer_t *w,uint64_t value)
{
    char text[21];const int n=snprintf(text,sizeof(text),"%" PRIu64,value);
    return n>0 && (size_t)n<sizeof(text) && emit(w,text,(size_t)n);
}
static bool signed_number(writer_t *w,int64_t value)
{
    char text[21];const int n=snprintf(text,sizeof(text),"%" PRId64,value);
    return n>0 && (size_t)n<sizeof(text) && emit(w,text,(size_t)n);
}
static bool boolean(writer_t *w,bool value){return literal(w,value?"true":"false");}
static bool string(writer_t *w,const char *text,size_t capacity)
{
    const char *end=memchr(text,0,capacity);
    if(!end || !literal(w,"\""))return false;
    const char *run=text;
    for(const char *p=text;p<end;p++){
        const unsigned char c=(unsigned char)*p;
        if(c>=32 && c!='"' && c!='\\')continue;
        if(!emit(w,run,(size_t)(p-run)))return false;
        const char *escape=NULL;
        switch(c){
        case '"':escape="\\\"";break;case '\\':escape="\\\\";break;
        case '\b':escape="\\b";break;case '\f':escape="\\f";break;
        case '\n':escape="\\n";break;case '\r':escape="\\r";break;case '\t':escape="\\t";break;
        default:break;
        }
        if(escape){if(!literal(w,escape))return false;}
        else {const char hex[]="0123456789abcdef";char unicode[6]={'\\','u','0','0',hex[c>>4],hex[c&15u]};if(!emit(w,unicode,sizeof(unicode)))return false;}
        run=p+1;
    }
    return emit(w,run,(size_t)(end-run)) && literal(w,"\"");
}
bool access_json_string(access_json_callback_t callback,void *context,const char *text,size_t capacity)
{ writer_t w={callback,context};return string(&w,text,capacity); }
// "actions":[ids],"conditions":[names] for one profile.
static bool actions(writer_t *w,const skac_profile_t *profile)
{
    static const char *const names[]={"\"ok\"","\"ko\"","\"always\"" };
    if(profile->action_count>SKAC_RULE_ACTIONS || !literal(w,",\"actions\":["))return false;
    for(size_t a=0;a<profile->action_count;a++)if((a && !literal(w,",")) || !number(w,profile->action_ids[a]))return false;
    if(!literal(w,"],\"conditions\":["))return false;
    for(size_t a=0;a<profile->action_count;a++){
        const unsigned c=SKAC_RULE_CONDITION(profile,a);
        if((a && !literal(w,",")) || c>2u || !literal(w,names[c]))return false;
    }
    return literal(w,"]");
}
// Default access method filter as ["PIN","Fingerprint","NFC"].
static bool methods(writer_t *w,uint8_t mask)
{
    static const char *const names[]={NULL,"\"PIN\"","\"Fingerprint\"","\"NFC\""};
    bool first=true;
    if(!literal(w,"["))return false;
    for(unsigned m=SKAC_METHOD_PIN;m<=SKAC_METHOD_NFC;m++)if(mask&SKAC_METHOD_BIT(m)){
        if((!first && !literal(w,",")) || !literal(w,names[m]))return false;
        first=false;
    }
    return literal(w,"]");
}
static bool gpio_array(writer_t *w,uint64_t mask)
{
    if(!literal(w,"["))return false;
    bool first=true;
    for(unsigned pin=0;pin<64;pin++)if(mask&(UINT64_C(1)<<pin)){
        if((!first && !literal(w,",")) || !number(w,pin))return false;
        first=false;
    }
    return literal(w,"]");
}
static bool target_text(writer_t *w,skac_target_t target)
{
    const char *name=skac_target_name(target);
    return name && literal(w,"\"") && literal(w,name) && literal(w,"\"");
}
static bool role(writer_t *w,int pin,bool active_low)
{
    if(pin==SKAC_GPIO_UNUSED)return literal(w,"null");
    return literal(w,"{\"gpio\":") && signed_number(w,pin) &&
        literal(w,",\"active_low\":") && boolean(w,active_low) && literal(w,"}");
}
static bool board(writer_t *w,const access_settings_t *s)
{
    if(!s->board.configured)return literal(w,"null");
    if(!literal(w,"{\"schema\":4,\"target\":") ||
        !target_text(w,s->hardware.target) ||
        !literal(w,",\"name\":") || !string(w,s->board.name,sizeof(s->board.name)) ||
        !literal(w,",\"gpio\":") || !gpio_array(w,s->board.gpio) ||
        !literal(w,",\"reserved_gpio\":") || !gpio_array(w,s->board.reserved_gpio) ||
        !literal(w,",\"led\":") || !role(w,s->hardware.led_gpio,s->hardware.led_active_low) ||
        !literal(w,",\"button\":") || !role(w,s->hardware.button_gpio,s->hardware.button_active_low))return false;
    return literal(w,"}");
}
static bool outputs(writer_t *w,const access_settings_t *s)
{
    if(!literal(w,"["))return false;
    for(size_t i=0;i<s->hardware.output_count;i++) {
        const skac_output_t *v=&s->hardware.outputs[i];
        if((i && !literal(w,",")) || !literal(w,"{\"name\":") || !string(w,v->name,sizeof(v->name)) ||
           !literal(w,",\"gpio\":") || !signed_number(w,v->gpio) ||
           !literal(w,",\"active_low\":") || !boolean(w,v->active_low) ||
           !literal(w,",\"enabled\":") || !boolean(w,!v->disabled) || !literal(w,"}"))return false;
    }
    return literal(w,"]");
}
static const char *kind_text(skac_action_kind_t kind)
{
    return kind==SKAC_ACTION_PULSE?"pulse":kind==SKAC_ACTION_SET_ACTIVE?"on":
        kind==SKAC_ACTION_SET_INACTIVE?"off":kind==SKAC_ACTION_TOGGLE?"toggle":
        kind==SKAC_ACTION_HTTP?"http":"mqtt";
}
static const char *method_text(skac_method_t method)
{
    return method==SKAC_METHOD_PIN?"PIN":method==SKAC_METHOD_NFC?"NFC":
        method==SKAC_METHOD_FINGERPRINT?"Fingerprint":"Lock";
}
bool access_json_write(const access_settings_t *s,access_json_callback_t callback,void *context,
                       bool config_only)
{
    if(!s || !callback || s->device_count>SKAC_MAX_KEYPADS || s->hardware.output_count>SKAC_MAX_OUTPUTS ||
       s->core.policy.action_count>SKAC_MAX_ACTIONS || s->core.policy.credential_count>SKAC_MAX_CREDENTIALS)return false;
    for(size_t i=0;i<SKAC_PROFILES;i++)if(s->core.policy.profiles[i].action_count>SKAC_RULE_ACTIONS)return false;
    writer_t w={callback,context};
    if(!literal(&w,"{\"schema\":") || !number(&w,ACCESS_PROFILE_SCHEMA) || !literal(&w,",\"target\":") ||
       !target_text(&w,s->hardware.target) ||
       !literal(&w,",\"revision\":") || !number(&w,s->revision) ||
       !literal(&w,",\"hardware_generation\":") || !number(&w,s->hardware.generation) ||
       !literal(&w,",\"board\":") || !board(&w,s) ||
       !literal(&w,",\"outputs\":") || !outputs(&w,s) ||
       !literal(&w,",\"devices\":["))return false;
    for(size_t i=0;i<s->device_count;i++){
        const access_device_t *d=&s->devices[i];char id[18];access_device_text(d->id,id);
        const skac_default_access_t *def=NULL;
        for(size_t j=0;j<SKAC_MAX_KEYPADS;j++)if(s->core.policy.defaults[j].keypad==d->id)def=&s->core.policy.defaults[j];
        if((i && !literal(&w,",")) || !literal(&w,"{\"id\":") || !string(&w,id,sizeof(id)) ||
           !literal(&w,",\"generation\":") || !number(&w,d->generation) ||
           !literal(&w,d->suspended?",\"suspended\":true":",\"suspended\":false") ||
           !literal(&w,",\"default_profile\":") || !number(&w,def?def->profile:0) ||
           !literal(&w,",\"default_methods\":") || !methods(&w,def?def->methods:0) || !literal(&w,"}"))return false;
    }
    if(!literal(&w,"],\"actions\":["))return false;
    for(size_t i=0;i<s->core.policy.action_count;i++){
        const skac_action_t *v=&s->core.policy.actions[i];const access_action_info_t *info=&s->actions[i];
        const char *kind=kind_text(v->kind);
        const char *url="",*headers="",*body="";
        if(v->kind==SKAC_ACTION_HTTP)access_http_unpack(info,&url,&headers,&body);
        const char *payload=v->kind==SKAC_ACTION_MQTT?access_mqtt_payload(info):NULL;
        if(v->kind==SKAC_ACTION_MQTT && !payload)return false;
        const char *http_method=v->kind==SKAC_ACTION_HTTP?access_http_method(info):NULL;
        if(v->kind==SKAC_ACTION_HTTP && !http_method)return false;
        if((i && !literal(&w,",")) || !literal(&w,"{\"id\":") || !number(&w,v->id) ||
           !literal(&w,",\"name\":") || !string(&w,info->name,sizeof(info->name)) ||
           !literal(&w,",\"enabled\":") || !boolean(&w,!v->disabled) ||
           !literal(&w,",\"kind\":") || !string(&w,kind,strlen(kind)+1) ||
           (v->kind!=SKAC_ACTION_MQTT && v->kind!=SKAC_ACTION_HTTP &&
            (!literal(&w,",\"output\":") || v->output_index>=s->hardware.output_count ||
             !string(&w,s->hardware.outputs[v->output_index].name,sizeof(s->hardware.outputs[v->output_index].name)))) ||
           (v->kind==SKAC_ACTION_PULSE && (!literal(&w,",\"pulse_ms\":") || !number(&w,v->pulse_ms))) ||
           (v->kind==SKAC_ACTION_MQTT &&
            (!literal(&w,v->escape_mode==SKAC_ESCAPE_JSON?",\"escape_mode\":\"json\"":",\"escape_mode\":\"text\"") ||
             !literal(&w,",\"topic\":") || !string(&w,info->topic,sizeof(info->topic)) ||
             !literal(&w,",\"payload\":") || !string(&w,payload,strlen(payload)+1u))) ||
           (v->kind==SKAC_ACTION_HTTP &&
            (!literal(&w,v->escape_mode==SKAC_ESCAPE_JSON?",\"escape_mode\":\"json\"":",\"escape_mode\":\"text\"") ||
             !literal(&w,",\"method\":") || !string(&w,http_method,strlen(http_method)+1) ||
             !literal(&w,",\"timeout_ms\":") || !number(&w,info->http.timeout_ms) ||
             !literal(&w,",\"url\":\"\",\"headers\":\"\",\"body\":\"\",\"secrets_configured\":") ||
             !boolean(&w,!config_only && url[0]!=0))) || !literal(&w,"}"))return false;
    }
    if(!literal(&w,"],\"schedules\":["))return false;
    bool first=true;
    for(size_t i=0;i<SKAC_SCHEDULES;i++){
        const skac_schedule_t *v=&s->core.policy.schedules[i];
        if(!v->window_count)continue;
        if(v->window_count>SKAC_SCHEDULE_WINDOWS || (!first && !literal(&w,",")) || !literal(&w,"{\"slot\":") || !number(&w,i+1u) ||
           !literal(&w,",\"name\":") || !string(&w,v->name,sizeof(v->name)) || !literal(&w,",\"windows\":["))return false;
        for(size_t x=0;x<v->window_count;x++)
            if((x && !literal(&w,",")) || !literal(&w,"{\"days\":") || !number(&w,v->windows[x].days) ||
               !literal(&w,",\"start\":") || !number(&w,v->windows[x].start) ||
               !literal(&w,",\"end\":") || !number(&w,v->windows[x].end) || !literal(&w,"}"))return false;
        if(!literal(&w,"]}"))return false;
        first=false;
    }
    if(!literal(&w,"],\"profiles\":["))return false;
    first=true;
    for(size_t i=0;i<SKAC_PROFILES;i++){
        const skac_profile_t *v=&s->core.policy.profiles[i];
        if(!v->name[0])continue;
        if((!first && !literal(&w,",")) || !literal(&w,"{\"slot\":") || !number(&w,i+1u) ||
           !literal(&w,",\"name\":") || !string(&w,v->name,sizeof(v->name)) ||
           !literal(&w,",\"schedule\":") || !number(&w,v->schedule) ||
           !actions(&w,v) || !literal(&w,"}"))return false;
        first=false;
    }
    if(!literal(&w,"],\"credentials\":["))return false;
    for(size_t i=0;i<s->core.policy.credential_count;i++){
        const skac_credential_t *v=&s->core.policy.credentials[i];char id[18];access_device_text(v->key.keypad,id);
        const char *method=method_text(v->key.method);
        if((i && !literal(&w,",")) || !literal(&w,"{\"keypad\":") || !string(&w,id,sizeof(id)) ||
           !literal(&w,",\"generation\":") || !number(&w,v->key.pairing_generation) ||
           !literal(&w,",\"method\":") || !string(&w,method,strlen(method)+1) ||
           !literal(&w,",\"reference\":") || !number(&w,v->key.device_reference) ||
           !literal(&w,",\"name\":") || !string(&w,v->label,sizeof(v->label)) ||
           !literal(&w,",\"enabled\":") || !boolean(&w,v->enabled) ||
           !literal(&w,",\"profile\":") ||
           !(v->profile==SKAC_PROFILE_DEFAULT?literal(&w,"\"default\""):number(&w,v->profile)) ||
           !literal(&w,",\"single_use\":") || !boolean(&w,v->single_use) || !literal(&w,"}"))return false;
    }
    return literal(&w,"]}");
}
