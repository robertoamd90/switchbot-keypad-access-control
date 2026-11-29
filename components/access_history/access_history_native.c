// SPDX-License-Identifier: GPL-3.0-only
#include "access_history.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "nvs.h"
#include "skac_config.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#define HISTORY_QUEUE 8u
#define HISTORY_EXPORT 8u
#define HISTORY_HEAP_RESERVE 40000u
static struct {
    SemaphoreHandle_t mutex, io;
    QueueHandle_t queue;
    access_history_ring_t *ring;
    uint64_t slots[ACCESS_HISTORY_MAX], persisted, revision, clear_all;
    struct {uint64_t keypad, cutoff;} clears[4];
    uint32_t dropped;
    bool ready, dirty, storage_error;
} history;
static uint64_t now_ms(void){return (uint64_t)esp_timer_get_time()/1000;}
static void slot_key(unsigned slot,char key[8]){snprintf(key,8,"r%03u",slot);}
// Caller holds history.mutex. Receive only while holding it, so an explicit
// flush/clear cannot miss a worker-dequeued record waiting outside the lock.
static void drain_locked(void)
{
    access_history_record_t record;
    for(unsigned n=0;n<HISTORY_QUEUE && xQueueReceive(history.queue,&record,0)==pdTRUE;n++){
        bool cleared=record.uptime_ms<=history.clear_all;
        for(size_t i=0;i<4;i++)if(history.clears[i].keypad==record.keypad && record.uptime_ms<=history.clears[i].cutoff)cleared=true;
        if(!cleared && access_history_ring_append(history.ring,&record)){history.dirty=true;++history.revision;}
        else if(!cleared)__atomic_fetch_add(&history.dropped,1,__ATOMIC_RELAXED);
    }
}
static bool memory_budget(unsigned retention)
{
    if(retention==history.ring->retention)return true;
    const size_t bytes=access_history_ring_bytes(retention);
    return bytes && heap_caps_get_free_size(MALLOC_CAP_8BIT)+access_history_ring_bytes(history.ring->retention)
        >= bytes+HISTORY_HEAP_RESERVE && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)>=bytes;
}
static bool storage_budget(unsigned retention)
{
    nvs_stats_t stats;
    if(nvs_get_stats("config",&stats)!=ESP_OK)return false;
    size_t profile=0,occupied=0;
    nvs_handle_t nvs;
    const esp_err_t opened=nvs_open_from_partition("config","access",NVS_READONLY,&nvs);
    if(opened==ESP_OK){
        // The current access store selects one of two 2048-byte-chunk banks.
        // A present manifest is authoritative, including when it is corrupt;
        // never treat a missing legacy "state" key as an empty access profile.
        uint8_t manifest[20];size_t size=sizeof(manifest);
        const esp_err_t found=nvs_get_blob(nvs,"manifest",manifest,&size);
        if(found==ESP_OK){
            if(size!=sizeof(manifest)){nvs_close(nvs);return false;}
            const uint32_t bytes=(uint32_t)manifest[8]|(uint32_t)manifest[9]<<8|
                (uint32_t)manifest[10]<<16|(uint32_t)manifest[11]<<24;
            const uint32_t generation=(uint32_t)manifest[12]|(uint32_t)manifest[13]<<8|
                (uint32_t)manifest[14]<<16|(uint32_t)manifest[15]<<24;
            const uint32_t crc=(uint32_t)manifest[16]|(uint32_t)manifest[17]<<8|
                (uint32_t)manifest[18]<<16|(uint32_t)manifest[19]<<24;
            const bool valid=size==sizeof(manifest) && !memcmp(manifest,"SKAM",4) &&
                manifest[4]==1 && (manifest[5]=='a'||manifest[5]=='b') && !manifest[7] &&
                bytes && bytes<=24u*1024u && generation && manifest[6]==(bytes+2047u)/2048u &&
                crc==skac_crc32(manifest,16);
            if(!valid){nvs_close(nvs);return false;}
            profile=bytes;
        }else if(found==ESP_ERR_NVS_NOT_FOUND){
            const esp_err_t legacy=nvs_get_blob(nvs,"state",NULL,&profile);
            if(legacy!=ESP_OK && legacy!=ESP_ERR_NVS_NOT_FOUND){nvs_close(nvs);return false;}
        }else {nvs_close(nvs);return false;}
        nvs_close(nvs);
    }else if(opened!=ESP_ERR_NVS_NOT_FOUND)return false;
    for(unsigned i=0;i<ACCESS_HISTORY_MAX;i++)if(history.slots[i])++occupied;
    // Reserve two more access-profile writes plus page/headroom. NVS may still
    // reject fragmentation; that failure is reported without erasing storage.
    size_t profile_entries=3u; // 20-byte manifest: two blob overhead entries plus data.
    for(size_t remaining=profile;remaining;){
        const size_t chunk=remaining>2048u?2048u:remaining;
        profile_entries+=2u+(chunk+31u)/32u;remaining-=chunk;
    }
    // Replacement slots are written before pruning. Include their bounded
    // transient headroom as well as the eventual configured slot count.
    const size_t replacement=retention<ACCESS_HISTORY_MAX-retention?retention:ACCESS_HISTORY_MAX-retention;
    const size_t slots=retention+replacement;
    const size_t extra=slots>occupied?(slots-occupied)*10u:0;
    return stats.free_entries>=extra+2u*profile_entries+128u;
}
// io serializes NVS and retention/removal. The decision path never takes it.
static esp_err_t flush_locked(void)
{
    xSemaphoreTake(history.mutex,portMAX_DELAY);
    drain_locked();
    const bool dirty=history.dirty;
    const uint64_t target=history.ring->serial,revision=history.revision;
    const uint32_t retention=history.ring->retention;
    if(!dirty){xSemaphoreGive(history.mutex);return ESP_OK;}
    // This is a history-only mutex. Producers use only the zero-wait queue;
    // GPIO/planning never acquire it. Holding a stable ring during the bounded
    // batch avoids copying 128 records or racing clear/retention changes.
    nvs_handle_t nvs;
    esp_err_t result=nvs_open_from_partition("config","history",NVS_READWRITE,&nvs);
    if(result!=ESP_OK)goto finished;
    uint64_t updated_slots[ACCESS_HISTORY_MAX];memcpy(updated_slots,history.slots,sizeof(updated_slots));
    // Write replacement records before pruning old ones. An interrupted batch
    // recovers individually validated slots; it never needs a second full blob.
    uint64_t cursor=history.persisted;
    while(result==ESP_OK){
        access_history_record_t record={0};
        for(size_t i=0;i<history.ring->count;i++)if(history.ring->records[i].history_id>cursor && history.ring->records[i].history_id<=target){record=history.ring->records[i];break;}
        if(!record.history_id)break;
        uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];char key[8];
        if(!access_history_record_encode(&record,wire,sizeof(wire))){result=ESP_FAIL;break;}
        const unsigned slot=(unsigned)(record.history_id%ACCESS_HISTORY_MAX);slot_key(slot,key);
        result=nvs_set_blob(nvs,key,wire,sizeof(wire));
        if(result==ESP_OK)updated_slots[slot]=record.history_id;
        cursor=record.history_id;
    }
    for(unsigned slot=0;slot<ACCESS_HISTORY_MAX && result==ESP_OK;slot++){
        if(!updated_slots[slot])continue;
        bool keep=false;
        for(size_t i=0;i<history.ring->count;i++)if(history.ring->records[i].history_id==updated_slots[slot]){keep=true;break;}
        if(!keep){char key[8];slot_key(slot,key);result=nvs_erase_key(nvs,key);if(result==ESP_ERR_NVS_NOT_FOUND)result=ESP_OK;
            if(result==ESP_OK)updated_slots[slot]=0;}
    }
    if(result==ESP_OK)result=nvs_set_u32(nvs,"retention",retention);
    if(result==ESP_OK)result=nvs_set_u64(nvs,"serial",target);
    if(result==ESP_OK)result=nvs_commit(nvs);
    if(result==ESP_OK)memcpy(history.slots,updated_slots,sizeof(history.slots));
    nvs_close(nvs);
finished:
    history.storage_error=result!=ESP_OK;
    if(result==ESP_OK){history.persisted=target;if(history.revision==revision)history.dirty=false;}
    xSemaphoreGive(history.mutex);
    return result;
}
esp_err_t access_history_flush(void)
{
    if(!history.ready)return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(history.io,portMAX_DELAY);const esp_err_t result=flush_locked();xSemaphoreGive(history.io);return result;
}
static void worker(void *argument)
{
    (void)argument;uint64_t next=now_ms()+10000;
    for(;;){
        xSemaphoreTake(history.mutex,portMAX_DELAY);drain_locked();xSemaphoreGive(history.mutex);
        if(now_ms()>=next){(void)access_history_flush();next=now_ms()+10000;}
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
esp_err_t access_history_start(void)
{
    if(history.ready)return ESP_OK;
    history.mutex=xSemaphoreCreateMutex();history.io=xSemaphoreCreateMutex();
    history.queue=xQueueCreate(HISTORY_QUEUE,sizeof(access_history_record_t));
    if(!history.mutex || !history.io || !history.queue)return ESP_ERR_NO_MEM;
    unsigned retention=ACCESS_HISTORY_DEFAULT;uint32_t saved=retention;nvs_handle_t nvs;
    esp_err_t result=nvs_open_from_partition("config","history",NVS_READONLY,&nvs);
    if(result==ESP_OK){
        if(nvs_get_u32(nvs,"retention",&saved)==ESP_OK && access_history_ring_bytes(saved))retention=saved;
    }else if(result!=ESP_ERR_NVS_NOT_FOUND)history.storage_error=true;
    history.ring=malloc(access_history_ring_bytes(retention));
    if(!history.ring){if(result==ESP_OK)nvs_close(nvs);return ESP_ERR_NO_MEM;}
    access_history_ring_init(history.ring,retention);
    if(result==ESP_OK){
        (void)nvs_get_u64(nvs,"serial",&history.ring->serial);
        for(unsigned slot=0;slot<ACCESS_HISTORY_MAX;slot++){
            uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];size_t size=sizeof(wire);char key[8];slot_key(slot,key);
            const esp_err_t read=nvs_get_blob(nvs,key,wire,&size);access_history_record_t record;
            if(read==ESP_ERR_NVS_NOT_FOUND)continue;
            if(read!=ESP_OK || !access_history_record_decode(wire,size,&record) || record.history_id%ACCESS_HISTORY_MAX!=slot){history.storage_error=true;continue;}
            history.slots[slot]=record.history_id;
            if(record.history_id>history.ring->serial)history.ring->serial=record.history_id;
            size_t place=0;
            while(place<history.ring->count && history.ring->records[place].history_id<record.history_id)++place;
            if(history.ring->count==retention){if(!place)continue;memmove(history.ring->records,history.ring->records+1,(retention-1u)*sizeof(record));--history.ring->count;--place;}
            memmove(history.ring->records+place+1,history.ring->records+place,(history.ring->count-place)*sizeof(record));
            history.ring->records[place]=record;++history.ring->count;
        }
        nvs_close(nvs);
    }
    history.persisted=history.ring->serial;
    history.ready=true;
    if(xTaskCreate(worker,"access-history",4096,NULL,2,NULL)!=pdPASS){history.ready=false;return ESP_ERR_NO_MEM;}
    return ESP_OK;
}
bool access_history_record(const access_history_record_t *record)
{
    if(!history.ready || !record)return false;
    if(xQueueSend(history.queue,record,0)==pdTRUE)return true;
    __atomic_fetch_add(&history.dropped,1,__ATOMIC_RELAXED);return false;
}
esp_err_t access_history_clear(uint64_t keypad)
{
    if(!history.ready)return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(history.io,portMAX_DELAY);xSemaphoreTake(history.mutex,portMAX_DELAY);
    access_history_ring_clear(history.ring,keypad);
    if(!keypad)history.clear_all=now_ms();
    else {size_t slot=0;for(size_t i=0;i<4;i++)if(!history.clears[i].keypad || history.clears[i].keypad==keypad){slot=i;break;}
        history.clears[slot].keypad=keypad;history.clears[slot].cutoff=now_ms();}
    history.dirty=true;++history.revision;xSemaphoreGive(history.mutex);
    const esp_err_t result=flush_locked();xSemaphoreGive(history.io);return result;
}
esp_err_t access_history_configure(unsigned retention)
{
    if(!history.ready || !access_history_ring_bytes(retention))return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(history.io,portMAX_DELAY);
    if(!memory_budget(retention) || !storage_budget(retention)){xSemaphoreGive(history.io);return ESP_ERR_NO_MEM;}
    access_history_ring_t *next=malloc(access_history_ring_bytes(retention));
    if(!next){xSemaphoreGive(history.io);return ESP_ERR_NO_MEM;}
    access_history_ring_init(next,retention);xSemaphoreTake(history.mutex,portMAX_DELAY);
    next->serial=history.ring->serial;next->count=history.ring->count<retention?history.ring->count:(uint16_t)retention;
    memcpy(next->records,history.ring->records+history.ring->count-next->count,next->count*sizeof(next->records[0]));
    access_history_ring_t *previous=history.ring;history.ring=next;history.dirty=true;++history.revision;
    xSemaphoreGive(history.mutex);free(previous);
    const esp_err_t result=flush_locked();xSemaphoreGive(history.io);return result;
}
cJSON *access_history_export_for(uint64_t keypad_filter,unsigned offset)
{
    if(!history.ready)return NULL;
    // HTTP snapshots at most eight immutable records, regardless of retention.
    access_history_record_t *records=malloc(HISTORY_EXPORT*sizeof(*records));
    if(!records)return NULL;
    xSemaphoreTake(history.mutex,portMAX_DELAY);
    const unsigned retention=history.ring->retention,count=history.ring->count;
    unsigned matched=0,exported=0;
    for(size_t i=count;i>0;i--){
        const access_history_record_t *v=&history.ring->records[i-1];
        if(keypad_filter && v->keypad!=keypad_filter)continue;
        if(matched>=offset && exported<HISTORY_EXPORT)records[exported++]=*v;
        ++matched;
    }
    const bool storage_error=history.storage_error,dirty=history.dirty;
    xSemaphoreGive(history.mutex);
    cJSON *root=cJSON_CreateObject();if(!root){free(records);return NULL;}
    cJSON *events=cJSON_AddArrayToObject(root,"events"),*available=cJSON_AddArrayToObject(root,"available_retention");
    if(!events || !available)goto failed;
    if(!cJSON_AddNumberToObject(root,"retention",retention) || !cJSON_AddNumberToObject(root,"count",count) ||
       !cJSON_AddNumberToObject(root,"total",matched) || !cJSON_AddNumberToObject(root,"offset",offset) ||
       !cJSON_AddNumberToObject(root,"next_offset",offset<matched && exported<matched-offset?offset+exported:0) ||
       !cJSON_AddNumberToObject(root,"export_limit",HISTORY_EXPORT) || !cJSON_AddNumberToObject(root,"dropped",__atomic_load_n(&history.dropped,__ATOMIC_RELAXED)) ||
       !cJSON_AddBoolToObject(root,"storage_error",storage_error) || !cJSON_AddBoolToObject(root,"pending_save",dirty) ||
       !cJSON_AddNumberToObject(root,"flush_interval_ms",10000))goto failed;
    xSemaphoreTake(history.io,portMAX_DELAY);
    for(unsigned n=32;n<=128;n*=2)if(memory_budget(n) && storage_budget(n))
        if(!cJSON_AddItemToArray(available,cJSON_CreateNumber(n))){xSemaphoreGive(history.io);goto failed;}
    xSemaphoreGive(history.io);
    for(unsigned i=0;i<exported;i++){
        const access_history_record_t *v=&records[i];char boot[17],keypad[18],id[21];
        snprintf(boot,sizeof(boot),"%016" PRIx64,v->boot_id);snprintf(id,sizeof(id),"%" PRIu64,v->history_id);
        snprintf(keypad,sizeof(keypad),"%02X:%02X:%02X:%02X:%02X:%02X",(unsigned)(v->keypad>>40)&255u,(unsigned)(v->keypad>>32)&255u,(unsigned)(v->keypad>>24)&255u,(unsigned)(v->keypad>>16)&255u,(unsigned)(v->keypad>>8)&255u,(unsigned)v->keypad&255u);
        cJSON *o=cJSON_CreateObject();if(!o || !cJSON_AddItemToArray(events,o)){cJSON_Delete(o);goto failed;}
        if(!cJSON_AddStringToObject(o,"id",id) || !cJSON_AddStringToObject(o,"boot_id",boot) ||
           !(v->manual_test?cJSON_AddNullToObject(o,"keypad"):cJSON_AddStringToObject(o,"keypad",keypad)) ||
           !cJSON_AddStringToObject(o,"source",v->manual_test?"manual_test":"credential") || !cJSON_AddNumberToObject(o,"generation",v->generation) ||
           !cJSON_AddNumberToObject(o,"sequence",(double)v->sequence) || !cJSON_AddNumberToObject(o,"uptime_ms",(double)v->uptime_ms) ||
           !cJSON_AddBoolToObject(o,"time_valid",v->time_valid) || !cJSON_AddNumberToObject(o,"wall_time_ms",(double)v->wall_time_ms) ||
           !cJSON_AddNumberToObject(o,"method",v->method) || !cJSON_AddNumberToObject(o,"reference",v->reference) ||
           !cJSON_AddNumberToObject(o,"decision",v->decision) || !cJSON_AddNumberToObject(o,"action_count",v->action_count) ||
           !cJSON_AddBoolToObject(o,"action_failed",v->failed) || !cJSON_AddStringToObject(o,"name",v->label) ||
           !cJSON_AddStringToObject(o,"actions",v->actions))goto failed;
        cJSON *ids=cJSON_AddArrayToObject(o,"action_ids"),*outcomes=cJSON_AddArrayToObject(o,"action_outcomes");
        if(!ids || !outcomes || !cJSON_AddBoolToObject(o,"action_ids_known",v->action_ids_known))goto failed;
        if(v->action_ids_known)for(size_t a=0;a<4 && a<v->action_count;a++)
            if(!cJSON_AddItemToArray(ids,cJSON_CreateNumber(v->action_ids[a])) ||
               !cJSON_AddItemToArray(outcomes,cJSON_CreateNumber(v->action_outcomes[a])))goto failed;
    }
    free(records);return root;
failed:
    free(records);cJSON_Delete(root);return NULL;
}
cJSON *access_history_export(void){return access_history_export_for(0,0);}
