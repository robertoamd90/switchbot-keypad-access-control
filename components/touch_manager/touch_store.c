// SPDX-License-Identifier: GPL-3.0-only
#include "touch_store.h"
#include "skac_crypto.h"
#include <string.h>
#include <stdio.h>
static void put32(uint8_t *out,uint32_t n) { for(unsigned i=0;i<4;i++)out[i]=(uint8_t)(n>>(8*i)); }
static uint32_t get32(const uint8_t *in) { uint32_t n=0;for(unsigned i=0;i<4;i++)n|=(uint32_t)in[i]<<(8*i);return n; }
static bool valid(const touch_devices_t *devices)
{
    if (!devices || devices->count>TOUCH_KEYPADS_MAX) return false;
    for(size_t i=0;i<devices->count;i++) {
        const touch_device_record_t *record=&devices->records[i];
        if(record->address_type>1 || !record->generation || !record->name[0] ||
           !memchr(record->name,0,sizeof(record->name)) || record->battery < -1 || record->battery>100) return false;
        for(size_t j=0;j<i;j++)if(!memcmp(record->mac,devices->records[j].mac,6))return false;
    }
    return true;
}
skac_result_t touch_devices_encode(const touch_devices_t *devices,uint8_t *out,size_t capacity,size_t *written)
{
    if(written)*written=0;
    if(!out || !written || !valid(devices))return SKAC_INVALID;
    const size_t size=12+92*devices->count;
    if(capacity<size)return SKAC_CAPACITY;
    memset(out,0,size);memcpy(out,"SKP2",4);out[4]=(uint8_t)devices->count;
    for(size_t i=0;i<devices->count;i++) {
        const touch_device_record_t *record=&devices->records[i];uint8_t *row=out+8+92*i;
        row[0]=record->address_type;memcpy(row+1,record->mac,6);memcpy(row+7,record->key,16);
        put32(row+23,record->generation);memcpy(row+27,record->name,strlen(record->name));
        row[91]=record->battery<0 ? 255 : (uint8_t)record->battery;
    }
    put32(out+size-4,skac_crc32(out,size-4));*written=size;return SKAC_OK;
}
skac_result_t touch_devices_decode(const uint8_t *data,size_t length,touch_devices_t *out)
{
    if(!out)return SKAC_INVALID;
    skac_crypto_zero(out,sizeof(*out));
    if(!data || length<12 || length>TOUCH_DEVICES_WIRE_MAX || memcmp(data,"SKP2",4) ||
       data[4]>TOUCH_KEYPADS_MAX || data[5] || data[6] || data[7] ||
       length!=12+92u*data[4] || skac_crc32(data,length-4)!=get32(data+length-4))return SKAC_CORRUPT;
    out->count=data[4];
    for(size_t i=0;i<out->count;i++) {
        const uint8_t *row=data+8+92*i;touch_device_record_t *record=&out->records[i];
        record->address_type=row[0];memcpy(record->mac,row+1,6);memcpy(record->key,row+7,16);
        record->generation=get32(row+23);memcpy(record->name,row+27,64);
        record->battery=row[91]==255 ? -1 : row[91];
    }
    if(valid(out))return SKAC_OK;
    skac_crypto_zero(out,sizeof(*out));return SKAC_CORRUPT;
}
skac_result_t touch_devices_legacy(const uint8_t *data,size_t length,const char *name,touch_devices_t *out)
{
    if(!out)return SKAC_INVALID;
    skac_crypto_zero(out,sizeof(*out));
    if(!data || length!=28 || data[0]!=1 || data[1]>1 || !get32(data+24))return SKAC_CORRUPT;
    out->count=1;touch_device_record_t *record=&out->records[0];
    record->address_type=data[1];memcpy(record->mac,data+2,6);memcpy(record->key,data+8,16);
    record->generation=get32(data+24);record->battery=-1;
    snprintf(record->name,sizeof(record->name),"%s",name && name[0] ? name : "Keypad Touch");
    return SKAC_OK;
}
