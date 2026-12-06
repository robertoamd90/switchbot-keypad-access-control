// SPDX-License-Identifier: GPL-3.0-only
#include "access_history.h"
#include "skac_config.h"
#include <string.h>
#include <limits.h>
bool access_history_retention_valid(unsigned n) { return n==32 || n==64 || n==128; }
size_t access_history_retained(const uint64_t ids[ACCESS_HISTORY_MAX],uint64_t serial,unsigned retention,
                               uint8_t order[ACCESS_HISTORY_MAX])
{
    size_t n=0;
    if(!ids || !order || !access_history_retention_valid(retention))return 0;
    // Slot is ID modulo capacity, so only the newest capacity IDs can be present.
    for(uint64_t id=serial;id && n<retention && serial-id<ACCESS_HISTORY_MAX;id--)
        if(ids[id%ACCESS_HISTORY_MAX]==id)order[n++]=(uint8_t)(id%ACCESS_HISTORY_MAX);
    return n;
}
static bool label_valid(const char *s,size_t n)
{ return memchr(s,0,n) && (!s[0] || skac_label_valid(s,n)); }
static bool record_valid(const access_history_record_t *v)
{
    if(!(v && v->boot_id && v->sequence && v->action_count<=128 &&
        (!v->time_valid || v->wall_time_ms>0) &&
        label_valid(v->label,sizeof(v->label)) && label_valid(v->actions,sizeof(v->actions))))return false;
    if(v->manual_test){
        if(v->keypad || v->generation || v->method || v->reference || v->decision>1 ||
           v->action_count!=1 || !v->action_ids_known || !v->action_ids[0] ||
           (v->action_outcomes[0]==0?(v->decision!=0 || !v->failed):
            v->failed!=(v->action_outcomes[0]>=4 && v->action_outcomes[0]!=7)))return false;
    }else if(!v->keypad || !v->generation || v->method<1 || v->method>4 ||
             (v->method==4 && v->reference) || v->decision>9u)return false; // 9: SKAC_DENY_NO_CLOCK (asserted in access_manager.c)
    for(size_t i=0;i<4;i++){
        const bool required=v->action_ids_known && i<v->action_count;
        if(required?!v->action_ids[i]:v->action_ids[i]!=0)return false;
        if(v->action_outcomes[i]>8 || (i>=v->action_count && v->action_outcomes[i]))return false;
    }
    return true;
}
static void put(uint8_t *p,uint64_t n,unsigned bytes)
{ for(unsigned i=0;i<bytes;i++)p[i]=(uint8_t)(n>>(i*8u)); }
static uint64_t get(const uint8_t *p,unsigned bytes)
{ uint64_t n=0;for(unsigned i=0;i<bytes;i++)n|=(uint64_t)p[i]<<(i*8u);return n; }
static void encode_record(const access_history_record_t *v,uint8_t *p)
{
    memset(p,0,224);
    put(p,v->boot_id,8);put(p+8,v->sequence,8);put(p+16,v->keypad,8);put(p+24,v->uptime_ms,8);
    put(p+32,v->history_id,8);put(p+40,v->time_valid?(uint64_t)v->wall_time_ms:0,8);put(p+48,v->generation,4);put(p+52,v->reference,4);
    p[56]=v->method;p[57]=v->decision;p[58]=v->action_count;p[59]=(uint8_t)((v->failed?1:0)|(v->time_valid?2:0)|(v->action_ids_known?4:0)|(v->manual_test?8:0));
    memcpy(p+60,v->label,strlen(v->label)+1);memcpy(p+108,v->actions,strlen(v->actions)+1);
    memcpy(p+204,v->action_outcomes,sizeof(v->action_outcomes));
    for(size_t i=0;i<4;i++)put(p+208u+i*4u,v->action_ids[i],4);
}
static bool decode_record(const uint8_t *p,unsigned version,access_history_record_t *v)
{
    memset(v,0,sizeof(*v));
    v->boot_id=get(p,8);v->sequence=get(p+8,8);v->keypad=get(p+16,8);v->uptime_ms=get(p+24,8);
    v->history_id=get(p+32,8);v->wall_time_ms=(int64_t)get(p+40,8);v->generation=(uint32_t)get(p+48,4);v->reference=(uint32_t)get(p+52,4);
    v->method=p[56];v->decision=p[57];v->action_count=p[58];v->failed=(p[59]&1)!=0;v->time_valid=(p[59]&2)!=0;
    memcpy(v->label,p+60,sizeof(v->label));memcpy(v->actions,p+108,sizeof(v->actions));
    if(version>=2){v->action_ids_known=(p[59]&4)!=0;for(size_t i=0;i<4;i++)v->action_ids[i]=(uint32_t)get(p+208u+i*4u,4);memcpy(v->action_outcomes,p+204,sizeof(v->action_outcomes));}
    if(version>=3)v->manual_test=(p[59]&8)!=0;
    const uint8_t allowed=version==1?3u:(version==2?7u:15u);
    return !(p[59]&~allowed) && (version>=2 || (!p[204] && !p[205] && !p[206] && !p[207])) && record_valid(v) &&
        (v->time_valid || !v->wall_time_ms) && v->history_id;
}
bool access_history_record_encode(const access_history_record_t *v,uint8_t *out,size_t n)
{
    if(!out || n<ACCESS_HISTORY_RECORD_WIRE_SIZE || !record_valid(v) || !v->history_id)return false;
    memset(out,0,24);memcpy(out,"SKAH",4);out[4]=3;put(out+6,32,2);put(out+8,1,2);put(out+12,v->history_id,8);
    encode_record(v,out+20);put(out+244,skac_crc32(out,244),4);return true;
}
bool access_history_record_decode(const uint8_t *p,size_t n,access_history_record_t *v)
{
    if(!v)return false;
    memset(v,0,sizeof(*v));
    if(!p || (n!=ACCESS_HISTORY_RECORD_WIRE_SIZE && n!=ACCESS_HISTORY_RECORD_WIRE_V1_SIZE) || memcmp(p,"SKAH",4) ||
       (p[4]<1 || p[4]>3) || n!=(p[4]==1?ACCESS_HISTORY_RECORD_WIRE_V1_SIZE:ACCESS_HISTORY_RECORD_WIRE_SIZE) || p[5] ||
       p[10] || p[11] || get(p+6,2)!=32 || get(p+8,2)!=1 || get(p+n-4,4)!=skac_crc32(p,n-4) ||
       !decode_record(p+20,p[4],v) || v->history_id!=get(p+12,8)){memset(v,0,sizeof(*v));return false;}
    return true;
}
