// SPDX-License-Identifier: GPL-3.0-only
#include "access_history.h"
#include "skac_config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static access_history_record_t record(uint64_t n)
{
    access_history_record_t v={.boot_id=1,.sequence=n,.keypad=n%2+1,.generation=3,
        .reference=7,.method=1,.decision=1,.action_count=1,.action_ids={100},.action_outcomes={1},.action_ids_known=true,.uptime_ms=n*1000};
    snprintf(v.label,sizeof(v.label),"Credential %llu",(unsigned long long)n);
    strcpy(v.actions,"Gate: applied");return v;
}
static access_history_record_t manual_record(uint64_t n)
{
    access_history_record_t v=record(n);
    v.keypad=0;v.generation=0;v.method=0;v.reference=0;v.manual_test=true;
    v.decision=1;v.action_count=1;v.action_ids_known=true;v.action_ids[0]=77;
    v.action_outcomes[0]=1;v.failed=false;
    strcpy(v.label,"Front gate");strcpy(v.actions,"Front gate: applied");
    return v;
}
static access_history_record_t stored(access_history_record_t v,uint64_t id){v.history_id=id;return v;}
static bool encodes(const access_history_record_t *v)
{
    uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];access_history_record_t copy=*v;
    if(!copy.history_id)copy.history_id=1;
    return access_history_record_encode(&copy,wire,sizeof(wire));
}
static void test_retained_window(void)
{
    uint64_t ids[ACCESS_HISTORY_MAX]={0};uint8_t order[ACCESS_HISTORY_MAX];
    assert(!access_history_retention_valid(0) && !access_history_retention_valid(33) && access_history_retention_valid(128));
    assert(!access_history_retained(ids,0,32,order) && !access_history_retained(ids,5,33,order));
    for(uint64_t id=1;id<=40;id++)ids[id%ACCESS_HISTORY_MAX]=id;
    assert(access_history_retained(ids,40,32,order)==32 && order[0]==40 && order[31]==9);
    assert(access_history_retained(ids,40,64,order)==40 && order[39]==1);
    // A scoped clear leaves gaps; older retained records fill the window.
    for(uint64_t id=21;id<=40;id+=2)ids[id]=0;
    assert(access_history_retained(ids,40,32,order)==30 && order[0]==40 && order[1]==38 && order[29]==1);
    // IDs wrap over the slot keys. Stale IDs outside the newest window are never retained.
    memset(ids,0,sizeof(ids));
    for(uint64_t id=1;id<=300;id++)ids[id%ACCESS_HISTORY_MAX]=id;
    assert(access_history_retained(ids,300,128,order)==128 && order[0]==300%ACCESS_HISTORY_MAX && order[127]==173%ACCESS_HISTORY_MAX);
    ids[261%ACCESS_HISTORY_MAX]=5;
    assert(access_history_retained(ids,300,128,order)==127);
    // An interrupted batch can leave the serial behind the newest stored slot only before boot recovery.
    assert(access_history_retained(ids,299,32,order)==32 && order[0]==299%ACCESS_HISTORY_MAX);
}
static void test_codec(void)
{
    uint8_t entry[ACCESS_HISTORY_RECORD_WIRE_SIZE];access_history_record_t v,original=stored(record(8),8);
    assert(access_history_record_encode(&original,entry,sizeof(entry)));
    assert(access_history_record_decode(entry,sizeof(entry),&v) && v.history_id==8 && !strcmp(v.label,"Credential 8"));
    assert(v.action_ids_known && v.action_ids[0]==100 && !v.action_ids[1]);
    assert(v.action_outcomes[0]==1 && !v.action_outcomes[1]);
    for(size_t i=0;i<sizeof(entry);i++){entry[i]^=1;assert(!access_history_record_decode(entry,sizeof(entry),&v) && !v.history_id);entry[i]^=1;}
    for(size_t i=0;i<sizeof(entry);i++)assert(!access_history_record_decode(entry,i,&v));
    assert(!access_history_record_encode(&original,entry,sizeof(entry)-1));
    v=record(9);assert(!access_history_record_encode(&v,entry,sizeof(entry)));
    // Wall time without a valid clock is never stored.
    v=stored(record(41),41);v.wall_time_ms=123;
    assert(access_history_record_encode(&v,entry,sizeof(entry)) && access_history_record_decode(entry,sizeof(entry),&v) && !v.wall_time_ms);
    v=stored(record(42),42);v.time_valid=true;v.wall_time_ms=1800000000000LL;
    assert(access_history_record_encode(&v,entry,sizeof(entry)) && access_history_record_decode(entry,sizeof(entry),&v) && v.time_valid);
    v.wall_time_ms=0;assert(!encodes(&v));
    v=record(43);v.method=0;assert(!encodes(&v));
    v=record(43);v.method=4;assert(!encodes(&v));v.reference=0;assert(encodes(&v));
    v=record(44);v.label[0]='\n';assert(!encodes(&v));
    printf("History RAM: record=%zu, slot=%u wire bytes, slot index=%zu bytes\n",
        sizeof(v),ACCESS_HISTORY_RECORD_WIRE_SIZE,ACCESS_HISTORY_MAX*sizeof(uint64_t));
}
static void crc_write(uint8_t *data,size_t n)
{
    const uint32_t crc=skac_crc32(data,n-4);
    for(unsigned i=0;i<4;i++)data[n-4+i]=(uint8_t)(crc>>(i*8));
}
static void test_v1_compatibility(void)
{
    access_history_record_t v=stored(record(1),1);v.action_count=4;
    v.action_ids[1]=200;v.action_ids[2]=300;v.action_ids[3]=400;
    v.action_outcomes[0]=2;v.action_outcomes[1]=3;v.action_outcomes[2]=4;v.action_outcomes[3]=6;
    const access_history_record_t first=v;
    uint8_t current[ACCESS_HISTORY_RECORD_WIRE_SIZE];
    assert(access_history_record_encode(&first,current,sizeof(current)));
    assert(access_history_record_decode(current,sizeof(current),&v) && v.action_ids[3]==400);
    const uint8_t expected_outcomes[]={2,3,4,6};
    assert(!memcmp(v.action_outcomes,expected_outcomes,sizeof(expected_outcomes)));
    // A legacy slot uses the same header with count 1 and its own serial.
    uint8_t slot[ACCESS_HISTORY_RECORD_WIRE_V1_SIZE];
    memcpy(slot,current,20+208);slot[4]=1;slot[20+59]&=3;memset(slot+20+204,0,4);crc_write(slot,sizeof(slot));
    assert(access_history_record_decode(slot,sizeof(slot),&v) && !v.action_ids_known && v.action_count==4);
    assert(!v.action_ids[0] && !v.action_outcomes[0] && !v.action_outcomes[3] && !strcmp(v.actions,"Gate: applied"));
    assert(access_history_record_encode(&v,current,sizeof(current)) && current[4]==3);
    assert(access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v) && !v.action_ids_known);
    slot[20+204]=1;crc_write(slot,sizeof(slot));
    assert(!access_history_record_decode(slot,sizeof(slot),&v));
    for(uint8_t outcome=0;outcome<=8;outcome++){
        v=record(3);v.history_id=3;v.action_outcomes[0]=outcome;
        assert(access_history_record_encode(&v,current,sizeof(current)));
        assert(access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v) && v.action_outcomes[0]==outcome);
    }
    current[20+204]=9;crc_write(current,ACCESS_HISTORY_RECORD_WIRE_SIZE);
    assert(!access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v));
    // Invalid known-ID combinations fail, rather than inventing action IDs.
    v=record(3);v.action_ids[0]=0;assert(!encodes(&v));
    v=record(3);v.action_ids_known=false;assert(!encodes(&v));
    v=record(3);v.action_outcomes[0]=9;assert(!encodes(&v));
    v=record(3);v.action_outcomes[3]=1;assert(!encodes(&v));
    v=stored(manual_record(3),3);
    assert(access_history_record_encode(&v,current,sizeof(current)) && current[4]==3);
    assert(current[20+59]&8);
    assert(access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v) && v.manual_test && !v.keypad && !v.generation && !v.method && !v.reference);
    v=manual_record(4);v.action_outcomes[0]=7;v.failed=false;assert(encodes(&v));
    v=manual_record(4);v.action_outcomes[0]=8;v.failed=true;assert(encodes(&v));
    v=manual_record(4);v.action_outcomes[0]=0;assert(!encodes(&v));
    v=manual_record(4);v.action_outcomes[0]=5;v.failed=false;assert(!encodes(&v));
    v=manual_record(4);v.action_ids_known=false;assert(!encodes(&v));
    v=manual_record(4);v.action_ids[0]=0;assert(!encodes(&v));
    v=manual_record(4);v.keypad=2;assert(!encodes(&v));
    v=manual_record(4);v.decision=2;assert(!encodes(&v));
    // Phase B decisions 8 (outside schedule) and 9 (no clock) are stored; 10 is not.
    v=record(9);v.decision=9;assert(encodes(&v));v.decision=10;assert(!encodes(&v));
    v=stored(manual_record(4),4);v.decision=0;v.action_outcomes[0]=6;v.failed=true;
    assert(access_history_record_encode(&v,current,sizeof(current)));
    current[20+59]|=0x10;crc_write(current,ACCESS_HISTORY_RECORD_WIRE_SIZE);assert(!access_history_record_decode(current,sizeof(current),&v));
    v=stored(manual_record(5),5);v.decision=0;v.action_outcomes[0]=0;v.failed=true;
    assert(access_history_record_encode(&v,current,sizeof(current)));
    const bool blocked_decoded=access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v);
    assert(blocked_decoded && v.manual_test && v.decision==0 && v.failed && v.action_outcomes[0]==0);
    v=manual_record(6);v.decision=0;v.action_outcomes[0]=0;v.failed=false;assert(!encodes(&v));
}
static void test_v2_compatibility(void)
{
    uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];
    const access_history_record_t credential=stored(record(1),1);access_history_record_t out;
    // Re-tag the ordinary v3 slot as v2; old readers ignored the new origin bit.
    assert(access_history_record_encode(&credential,wire,sizeof(wire)));
    wire[4]=2;wire[20+59]&=(uint8_t)~8u;crc_write(wire,sizeof(wire));
    assert(access_history_record_decode(wire,sizeof(wire),&out) && !out.manual_test && out.keypad==credential.keypad);
    wire[20+59]|=8;crc_write(wire,sizeof(wire));assert(!access_history_record_decode(wire,sizeof(wire),&out));
    wire[20+59]&=(uint8_t)~8u;
    wire[20+59]|=0x80;crc_write(wire,sizeof(wire));assert(!access_history_record_decode(wire,sizeof(wire),&out));
    // v1 and v2 always decode without manual origin; the v1 reserved bit is invalid.
    uint8_t legacy[ACCESS_HISTORY_RECORD_WIRE_V1_SIZE];
    assert(access_history_record_encode(&credential,wire,sizeof(wire)));
    memcpy(legacy,wire,sizeof(legacy));legacy[4]=1;legacy[20+59]&=3;legacy[20+59]|=8;memset(legacy+20+204,0,4);crc_write(legacy,sizeof(legacy));
    assert(!access_history_record_decode(legacy,sizeof(legacy),&out));
    legacy[20+59]&=(uint8_t)~8u;crc_write(legacy,sizeof(legacy));
    assert(access_history_record_decode(legacy,sizeof(legacy),&out) && !out.manual_test);
}
int main(void)
{
    test_retained_window();test_codec();test_v1_compatibility();test_v2_compatibility();puts("PASS history: retained slot window, immutable action IDs, v1/v2 compatibility, manual origin, time validity and corrupt/truncated codecs");return 0;
}
