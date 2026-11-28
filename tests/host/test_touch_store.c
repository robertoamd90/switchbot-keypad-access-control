// SPDX-License-Identifier: GPL-3.0-only
#include "touch_store.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    touch_devices_t source={0},decoded;uint8_t wire[TOUCH_DEVICES_WIRE_MAX];size_t length;
    for(unsigned i=0;i<TOUCH_KEYPADS_MAX;i++) {
        touch_device_record_t *record=&source.records[source.count++];
        record->mac[0]=(uint8_t)(i+1);record->key[0]=(uint8_t)(i+4);record->generation=i+1;
        snprintf(record->name,sizeof(record->name),"Public keypad %u",i);record->battery=i ? 75 : -1;
    }
    assert(touch_devices_encode(&source,wire,sizeof(wire),&length)==SKAC_OK);
    assert(touch_devices_decode(wire,length,&decoded)==SKAC_OK&&decoded.count==TOUCH_KEYPADS_MAX);
    for(size_t i=0;i<source.count;i++) {
        assert(!memcmp(source.records[i].mac,decoded.records[i].mac,6));
        assert(!memcmp(source.records[i].key,decoded.records[i].key,16));
        assert(source.records[i].generation==decoded.records[i].generation);
        assert(!strcmp(source.records[i].name,decoded.records[i].name));
    }
    wire[20]^=1;assert(touch_devices_decode(wire,length,&decoded)==SKAC_CORRUPT&&decoded.count==0);wire[20]^=1;
    assert(touch_devices_decode(wire,length-1,&decoded)==SKAC_CORRUPT);
    source.records[1]=source.records[0];assert(touch_devices_encode(&source,wire,sizeof(wire),&length)==SKAC_INVALID);
    uint8_t legacy[28]={1,0,1,2,3,4,5,6};legacy[8]=0xa1;legacy[24]=7;
    assert(touch_devices_legacy(legacy,28,"Existing keypad",&decoded)==SKAC_OK);
    assert(decoded.count==1&&decoded.records[0].key[0]==0xa1&&decoded.records[0].generation==7);
    assert(touch_devices_encode(&decoded,wire,sizeof(wire),&length)==SKAC_OK);
    assert(touch_devices_decode(wire,length,&source)==SKAC_OK&&!memcmp(source.records[0].key,legacy+8,16));
    legacy[24]=0;assert(touch_devices_legacy(legacy,28,NULL,&decoded)==SKAC_CORRUPT&&decoded.count==0);
    // Removing the last association still writes an authoritative new-format
    // empty table, rather than making the loader fall back to a legacy key.
    memset(&source,0,sizeof(source));
    assert(touch_devices_encode(&source,wire,sizeof(wire),&length)==SKAC_OK && length==12);
    memset(&decoded,0xa5,sizeof(decoded));
    assert(touch_devices_decode(wire,length,&decoded)==SKAC_OK && decoded.count==0);
    for(size_t i=0;i<sizeof(decoded.records);i++)assert(((const unsigned char*)decoded.records)[i]==0);
    puts("PASS multi-keypad private settings: independent keys, legacy preservation, CRC/bounds/duplicates, no real data");
    return 0;
}
