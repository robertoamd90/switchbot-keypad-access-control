// SPDX-License-Identifier: GPL-3.0-only
#include "access_history.h"
#include "skac_config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static access_history_ring_t *ring(unsigned n)
{
    access_history_ring_t *r=malloc(access_history_ring_bytes(n));assert(r);access_history_ring_init(r,n);return r;
}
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
static void test_ring(void)
{
    assert(!access_history_ring_bytes(0) && !access_history_ring_bytes(33));
    access_history_ring_t *r=ring(32);
    access_history_record_t v;
    for(uint64_t i=1;i<=40;i++){access_history_record_t v=record(i);assert(access_history_ring_append(r,&v));strcpy(v.label,"Changed later");}
    assert(r->count==32 && r->serial==40 && r->records[0].sequence==9);
    assert(!strcmp(r->records[31].label,"Credential 40"));
    assert(r->records[31].history_id==40 && !r->records[31].time_valid && !r->records[31].wall_time_ms);
    access_history_ring_clear(r,1);assert(r->count==16 && r->serial==40);
    for(size_t i=0;i<r->count;i++)assert(r->records[i].keypad==2);
    v=manual_record(40);assert(access_history_ring_append(r,&v));
    access_history_ring_clear(r,2);assert(r->count==1 && r->records[0].manual_test);
    access_history_ring_clear(r,0);assert(!r->count);
    v=record(41);v.wall_time_ms=123;
    assert(access_history_ring_append(r,&v));assert(!r->records[r->count-1].wall_time_ms);
    v=record(42);v.time_valid=true;v.wall_time_ms=1800000000000LL;
    assert(access_history_ring_append(r,&v));assert(r->records[r->count-1].time_valid);
    v.method=0;assert(!access_history_ring_append(r,&v));
    v=record(43);v.method=4;assert(!access_history_ring_append(r,&v));v.reference=0;assert(access_history_ring_append(r,&v));
    v=record(44);v.label[0]='\n';assert(!access_history_ring_append(r,&v));
    v=record(45);v.time_valid=true;assert(!access_history_ring_append(r,&v));
    access_history_ring_clear(r,0);assert(!r->count && r->serial==44);
    assert(!access_history_ring_retention(r,64));free(r);
    r=ring(128);
    for(uint64_t i=1;i<=128;i++){v=record(i);assert(access_history_ring_append(r,&v));}
    assert(access_history_ring_retention(r,64) && r->count==64 && r->records[0].sequence==65);
    assert(access_history_ring_retention(r,32) && r->count==32 && r->records[0].sequence==97);free(r);
}
static void test_codec(void)
{
    access_history_ring_t *r=ring(32),*decoded=ring(32);
    for(uint64_t i=1;i<=32;i++){access_history_record_t v=record(i);assert(access_history_ring_append(r,&v));}
    uint8_t wire[24u+32u*224u];size_t n=0;
    assert(access_history_encode(r,wire,sizeof(wire),&n) && n==sizeof(wire));
    assert(access_history_decode(wire,n,decoded,32));
    assert(decoded->retention==32 && decoded->serial==32 && decoded->count==32);
    assert(!memcmp(decoded->records,r->records,32*sizeof(r->records[0])));
    for(size_t i=0;i<n;i++)assert(!access_history_decode(wire,i,decoded,32) && !decoded->count);
    for(size_t i=0;i<n;i++){wire[i]^=1;assert(!access_history_decode(wire,n,decoded,32) && !decoded->count);wire[i]^=1;}
    uint8_t entry[ACCESS_HISTORY_RECORD_WIRE_SIZE];access_history_record_t v;
    assert(access_history_record_encode(&r->records[7],entry,sizeof(entry)));
    assert(access_history_record_decode(entry,sizeof(entry),&v) && v.history_id==8 && !strcmp(v.label,"Credential 8"));
    assert(v.action_ids_known && v.action_ids[0]==100 && !v.action_ids[1]);
    assert(v.action_outcomes[0]==1 && !v.action_outcomes[1]);
    for(size_t i=0;i<sizeof(entry);i++){entry[i]^=1;assert(!access_history_record_decode(entry,sizeof(entry),&v) && !v.history_id);entry[i]^=1;}
    assert(!access_history_encode(r,wire,n-1,&n));
    free(decoded);free(r);
    r=ring(128);decoded=ring(128);
    uint8_t *maximum=malloc(ACCESS_HISTORY_WIRE_MAX);assert(maximum);
    for(uint64_t i=1;i<=128;i++){v=record(i);assert(access_history_ring_append(r,&v));}
    assert(access_history_encode(r,maximum,ACCESS_HISTORY_WIRE_MAX,&n));
    assert(n==ACCESS_HISTORY_WIRE_MAX && access_history_decode(maximum,n,decoded,128));
    assert(decoded->count==128 && decoded->records[127].history_id==128);
    printf("History RAM: 32=%zu, 64=%zu, 128=%zu bytes; record=%zu, slot=%u wire bytes\n",
        access_history_ring_bytes(32),access_history_ring_bytes(64),access_history_ring_bytes(128),sizeof(v),ACCESS_HISTORY_RECORD_WIRE_SIZE);
    free(maximum);free(decoded);free(r);
}
static void crc_write(uint8_t *data,size_t n)
{
    const uint32_t crc=skac_crc32(data,n-4);
    for(unsigned i=0;i<4;i++)data[n-4+i]=(uint8_t)(crc>>(i*8));
}
static void test_v1_compatibility(void)
{
    access_history_ring_t *r=ring(32),*decoded=ring(32);
    access_history_record_t v=record(1);v.action_count=4;
    v.action_ids[1]=200;v.action_ids[2]=300;v.action_ids[3]=400;
    v.action_outcomes[0]=2;v.action_outcomes[1]=3;v.action_outcomes[2]=4;v.action_outcomes[3]=6;
    assert(access_history_ring_append(r,&v));v=record(2);assert(access_history_ring_append(r,&v));
    uint8_t current[24u+32u*224u],legacy[24u+32u*208u];size_t n=0;
    assert(access_history_encode(r,current,sizeof(current),&n));
    assert(access_history_decode(current,n,decoded,32) && decoded->records[0].action_ids[3]==400);
    const uint8_t expected_outcomes[]={2,3,4,6};
    assert(!memcmp(decoded->records[0].action_outcomes,expected_outcomes,sizeof(expected_outcomes)));
    memcpy(legacy,current,20);legacy[4]=1;
    for(size_t i=0;i<r->count;i++){
        memcpy(legacy+20u+i*208u,current+20u+i*224u,208);
        legacy[20u+i*208u+59u]&=3;
        memset(legacy+20u+i*208u+204u,0,4);
    }
    const size_t old_size=24u+(size_t)r->count*208u;crc_write(legacy,old_size);
    assert(access_history_decode(legacy,old_size,decoded,32) && decoded->count==2);
    assert(!decoded->records[0].action_ids_known && !decoded->records[0].action_ids[0]);
    assert(!decoded->records[0].action_outcomes[0] && !decoded->records[0].action_outcomes[3]);
    assert(decoded->records[0].action_count==4 && !strcmp(decoded->records[0].actions,"Gate: applied"));
    // A legacy slot uses the same header with count 1 and its own serial.
    uint8_t slot[ACCESS_HISTORY_RECORD_WIRE_V1_SIZE];
    assert(access_history_record_encode(&r->records[0],current,sizeof(current)));
    memcpy(slot,current,20+208);slot[4]=1;slot[20+59]&=3;memset(slot+20+204,0,4);crc_write(slot,sizeof(slot));
    assert(access_history_record_decode(slot,sizeof(slot),&v) && !v.action_ids_known && v.action_count==4);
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
    v=record(3);v.action_ids[0]=0;assert(!access_history_ring_append(r,&v));
    v=record(3);v.action_ids_known=false;assert(!access_history_ring_append(r,&v));
    v=record(3);v.action_outcomes[0]=9;assert(!access_history_ring_append(r,&v));
    v=record(3);v.action_outcomes[3]=1;assert(!access_history_ring_append(r,&v));
    v=manual_record(3);assert(access_history_ring_append(r,&v));
    assert(access_history_record_encode(&r->records[r->count-1],current,sizeof(current)) && current[4]==3);
    assert(current[20+59]&8);
    assert(access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v) && v.manual_test && !v.keypad && !v.generation && !v.method && !v.reference);
    v=manual_record(4);v.action_outcomes[0]=7;v.failed=false;assert(access_history_ring_append(r,&v));
    v=manual_record(4);v.action_outcomes[0]=8;v.failed=true;assert(access_history_ring_append(r,&v));
    v=manual_record(4);v.action_outcomes[0]=0;assert(!access_history_ring_append(r,&v));
    v=manual_record(4);v.action_outcomes[0]=5;v.failed=false;assert(!access_history_ring_append(r,&v));
    v=manual_record(4);v.action_ids_known=false;assert(!access_history_ring_append(r,&v));
    v=manual_record(4);v.action_ids[0]=0;assert(!access_history_ring_append(r,&v));
    v=manual_record(4);v.keypad=2;assert(!access_history_ring_append(r,&v));
    v=manual_record(4);v.decision=2;assert(!access_history_ring_append(r,&v));
    v=manual_record(4);v.decision=0;v.action_outcomes[0]=6;v.failed=true;assert(access_history_ring_append(r,&v));
    assert(access_history_record_encode(&r->records[r->count-1],current,sizeof(current)));
    current[20+59]|=0x10;crc_write(current,ACCESS_HISTORY_RECORD_WIRE_SIZE);assert(!access_history_record_decode(current,sizeof(current),&v));
    v=manual_record(5);v.decision=0;v.action_outcomes[0]=0;v.failed=true;assert(access_history_ring_append(r,&v));
    assert(access_history_record_encode(&r->records[r->count-1],current,sizeof(current)));
    const bool blocked_decoded=access_history_record_decode(current,ACCESS_HISTORY_RECORD_WIRE_SIZE,&v);
    assert(blocked_decoded && v.manual_test && v.decision==0 && v.failed && v.action_outcomes[0]==0);
    v=manual_record(6);v.decision=0;v.action_outcomes[0]=0;v.failed=false;assert(!access_history_ring_append(r,&v));
    free(decoded);free(r);
}
static void test_v2_compatibility_and_mixed_ring(void)
{
    access_history_ring_t *r=ring(32),*decoded=ring(32);uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];
    access_history_record_t credential=record(1),manual=manual_record(2),out;
    size_t n=0;
    assert(access_history_ring_append(r,&credential) && access_history_ring_append(r,&manual));
    uint8_t *bulk=malloc(24u+32u*224u);assert(bulk);
    assert(access_history_encode(r,bulk,24u+32u*224u,&n));
    assert(access_history_decode(bulk,n,decoded,32));
    assert(decoded->records[0].manual_test==false && decoded->records[1].manual_test);
    free(bulk);
    // Re-tag the ordinary v3 slot as v2; old readers ignored the new origin bit.
    assert(access_history_record_encode(&r->records[0],wire,sizeof(wire)));
    wire[4]=2;wire[20+59]&=(uint8_t)~8u;crc_write(wire,sizeof(wire));
    assert(access_history_record_decode(wire,sizeof(wire),&out) && !out.manual_test && out.keypad==credential.keypad);
    wire[20+59]|=8;crc_write(wire,sizeof(wire));assert(!access_history_record_decode(wire,sizeof(wire),&out));
    wire[20+59]&=(uint8_t)~8u;
    wire[20+59]|=0x80;crc_write(wire,sizeof(wire));assert(!access_history_record_decode(wire,sizeof(wire),&out));
    // v1 and v2 always decode without manual origin; the v1 reserved bit is invalid.
    uint8_t legacy[ACCESS_HISTORY_RECORD_WIRE_V1_SIZE];
    assert(access_history_record_encode(&r->records[0],wire,sizeof(wire)));
    memcpy(legacy,wire,sizeof(legacy));legacy[4]=1;legacy[20+59]&=3;legacy[20+59]|=8;memset(legacy+20+204,0,4);crc_write(legacy,sizeof(legacy));
    assert(!access_history_record_decode(legacy,sizeof(legacy),&out));
    legacy[20+59]&=(uint8_t)~8u;crc_write(legacy,sizeof(legacy));
    assert(access_history_record_decode(legacy,sizeof(legacy),&out) && !out.manual_test);
    access_history_ring_clear(decoded,credential.keypad);
    assert(decoded->count==1 && decoded->records[0].manual_test);
    access_history_ring_clear(decoded,0);assert(decoded->count==0);
    free(decoded);free(r);
}
int main(void)
{
    test_ring();test_codec();test_v1_compatibility();test_v2_compatibility_and_mixed_ring();puts("PASS history: bounded retention, immutable action IDs, v1/v2 compatibility, manual origin, scoped purge, time validity and corrupt/truncated codecs");return 0;
}
