// SPDX-License-Identifier: GPL-3.0-only
#include "access_history.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "nvs.h"
#include "skac_config.h"
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#define HISTORY_QUEUE 8u
#define HISTORY_EXPORT 8u
#define HISTORY_RETRY_MS 10000u
// Flash (one NVS blob per slot) is the archive. RAM holds the slot-ID index,
// the queue of records awaiting persistence and transient page buffers only.
static struct {
    SemaphoreHandle_t lock;
    QueueHandle_t queue;
    uint64_t slots[ACCESS_HISTORY_MAX], serial, clear_all;
    struct {uint64_t keypad, cutoff;} clears[4];
    unsigned retention;
    uint32_t dropped;
    bool ready, storage_error;
} history;
static uint64_t now_ms(void){return (uint64_t)esp_timer_get_time()/1000;}
static void slot_key(unsigned slot,char key[8]){snprintf(key,8,"r%03u",slot);}
static bool read_slot(nvs_handle_t nvs,unsigned slot,uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE],access_history_record_t *record)
{
    char key[8];size_t size=ACCESS_HISTORY_RECORD_WIRE_SIZE;slot_key(slot,key);
    return nvs_get_blob(nvs,key,wire,&size)==ESP_OK && access_history_record_decode(wire,size,record) &&
        record->history_id==history.slots[slot];
}
static bool cleared(const access_history_record_t *record)
{
    if(record->uptime_ms<=history.clear_all)return true;
    for(size_t i=0;i<4;i++)if(history.clears[i].keypad==record->keypad && record->uptime_ms<=history.clears[i].cutoff)return true;
    return false;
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
// Caller holds history.lock. Erase every slot outside the retained window.
static esp_err_t prune_locked(nvs_handle_t nvs)
{
    uint8_t order[ACCESS_HISTORY_MAX];bool keep[ACCESS_HISTORY_MAX]={0};
    const size_t kept=access_history_retained(history.slots,history.serial,history.retention,order);
    for(size_t i=0;i<kept;i++)keep[order[i]]=true;
    for(unsigned slot=0;slot<ACCESS_HISTORY_MAX;slot++){
        if(!history.slots[slot] || keep[slot])continue;
        char key[8];slot_key(slot,key);esp_err_t result=nvs_erase_key(nvs,key);
        if(result!=ESP_OK && result!=ESP_ERR_NVS_NOT_FOUND)return result;
        history.slots[slot]=0;
    }
    return ESP_OK;
}
// Caller holds history.lock, the only queue consumer. A record leaves the
// queue only after its slot is written, so the queue is also the retry buffer.
static esp_err_t persist_locked(void)
{
    access_history_record_t record;
    if(xQueuePeek(history.queue,&record,0)!=pdTRUE)return ESP_OK;
    nvs_handle_t nvs;
    esp_err_t result=nvs_open_from_partition("config","history",NVS_READWRITE,&nvs);
    if(result==ESP_OK){
        for(unsigned n=0;n<HISTORY_QUEUE && xQueuePeek(history.queue,&record,0)==pdTRUE;n++){
            if(!cleared(&record)){
                uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];char key[8];
                record.history_id=history.serial+1;
                if(access_history_record_encode(&record,wire,sizeof(wire))){
                    const unsigned slot=(unsigned)(record.history_id%ACCESS_HISTORY_MAX);slot_key(slot,key);
                    result=nvs_set_blob(nvs,key,wire,sizeof(wire));
                    if(result!=ESP_OK)break;
                    history.slots[slot]=history.serial=record.history_id;
                }else __atomic_fetch_add(&history.dropped,1,__ATOMIC_RELAXED);
            }
            (void)xQueueReceive(history.queue,&record,0);
        }
        if(result==ESP_OK)result=prune_locked(nvs);
        if(result==ESP_OK)result=nvs_set_u64(nvs,"serial",history.serial);
        if(result==ESP_OK)result=nvs_commit(nvs);
        nvs_close(nvs);
    }
    history.storage_error=result!=ESP_OK;
    return result;
}
esp_err_t access_history_flush(void)
{
    if(!history.ready)return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(history.lock,portMAX_DELAY);
    const esp_err_t result=persist_locked();
    xSemaphoreGive(history.lock);return result;
}
static void worker(void *argument)
{
    (void)argument;access_history_record_t record;
    for(;;){
        (void)xQueuePeek(history.queue,&record,portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(100)); // Let a short burst share one NVS transaction.
        if(access_history_flush()!=ESP_OK)vTaskDelay(pdMS_TO_TICKS(HISTORY_RETRY_MS));
    }
}
esp_err_t access_history_start(void)
{
    if(history.ready)return ESP_OK;
    history.lock=xSemaphoreCreateMutex();
    history.queue=xQueueCreate(HISTORY_QUEUE,sizeof(access_history_record_t));
    if(!history.lock || !history.queue)return ESP_ERR_NO_MEM;
    history.retention=ACCESS_HISTORY_DEFAULT;nvs_handle_t nvs;
    const esp_err_t result=nvs_open_from_partition("config","history",NVS_READONLY,&nvs);
    if(result==ESP_OK){
        uint32_t saved=0;
        if(nvs_get_u32(nvs,"retention",&saved)==ESP_OK && access_history_retention_valid(saved))history.retention=saved;
        (void)nvs_get_u64(nvs,"serial",&history.serial);
        for(unsigned slot=0;slot<ACCESS_HISTORY_MAX;slot++){
            uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];size_t size=sizeof(wire);char key[8];slot_key(slot,key);
            const esp_err_t read=nvs_get_blob(nvs,key,wire,&size);access_history_record_t record;
            if(read==ESP_ERR_NVS_NOT_FOUND)continue;
            if(read!=ESP_OK || !access_history_record_decode(wire,size,&record) || record.history_id%ACCESS_HISTORY_MAX!=slot){history.storage_error=true;continue;}
            history.slots[slot]=record.history_id;
            if(record.history_id>history.serial)history.serial=record.history_id;
        }
        nvs_close(nvs);
    }else if(result!=ESP_ERR_NVS_NOT_FOUND)history.storage_error=true;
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
    xSemaphoreTake(history.lock,portMAX_DELAY);
    const uint64_t cutoff=now_ms();nvs_handle_t nvs;
    // Queued records stay for normal persistence; the cutoff installed on
    // success drops older ones for the cleared source.
    esp_err_t result=nvs_open_from_partition("config","history",NVS_READWRITE,&nvs);
    if(result==ESP_OK){
        uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];access_history_record_t record;
        for(unsigned slot=0;slot<ACCESS_HISTORY_MAX && result==ESP_OK;slot++){
            if(!history.slots[slot] || (keypad && (!read_slot(nvs,slot,wire,&record) || record.keypad!=keypad)))continue;
            char key[8];slot_key(slot,key);result=nvs_erase_key(nvs,key);
            if(result==ESP_ERR_NVS_NOT_FOUND)result=ESP_OK;
            if(result==ESP_OK)history.slots[slot]=0;
        }
        if(result==ESP_OK)result=nvs_set_u64(nvs,"serial",history.serial);
        if(result==ESP_OK)result=nvs_commit(nvs);
        nvs_close(nvs);
    }
    history.storage_error=result!=ESP_OK;
    if(result==ESP_OK){
        if(!keypad)history.clear_all=cutoff;
        else {size_t slot=0;for(size_t i=0;i<4;i++)if(!history.clears[i].keypad || history.clears[i].keypad==keypad){slot=i;break;}
            history.clears[slot].keypad=keypad;history.clears[slot].cutoff=cutoff;}
    }
    xSemaphoreGive(history.lock);return result;
}
esp_err_t access_history_configure(unsigned retention)
{
    if(!history.ready || !access_history_retention_valid(retention))return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(history.lock,portMAX_DELAY);
    if(!storage_budget(retention)){xSemaphoreGive(history.lock);return ESP_ERR_NO_MEM;}
    nvs_handle_t nvs;
    esp_err_t result=nvs_open_from_partition("config","history",NVS_READWRITE,&nvs);
    if(result==ESP_OK){
        result=nvs_set_u32(nvs,"retention",retention);
        if(result==ESP_OK){history.retention=retention;result=prune_locked(nvs);}
        if(result==ESP_OK)result=nvs_commit(nvs);
        nvs_close(nvs);
    }
    history.storage_error=result!=ESP_OK;
    xSemaphoreGive(history.lock);return result;
}

// Page JSON is streamed: no cJSON tree beside a concurrent TLS handshake.
typedef struct {access_history_write_fn write;void *ctx;bool ok;} history_out_t;
static void out_raw(history_out_t *o,const char *data,size_t size){if(o->ok && size)o->ok=o->write(data,size,o->ctx);}
#define OUT_LITERAL(o,text) out_raw((o),(text),sizeof(text)-1)
static void out_fmt(history_out_t *o,const char *format,...)
{
    char text[192];va_list args;va_start(args,format);const int n=vsnprintf(text,sizeof(text),format,args);va_end(args);
    if(n<0 || (size_t)n>=sizeof(text))o->ok=false;else out_raw(o,text,(size_t)n);
}
static void out_string(history_out_t *o,const char *text,size_t capacity)
{
    out_raw(o,"\"",1);
    size_t run=0;
    for(size_t i=0;i<capacity && text[i];i++){
        const unsigned char c=(unsigned char)text[i];
        if(c!='"' && c!='\\' && c>=0x20){++run;continue;}
        out_raw(o,text+i-run,run);run=0;
        char escaped[7];if(c=='"' || c=='\\'){escaped[0]='\\';escaped[1]=(char)c;out_raw(o,escaped,2);}
        else{snprintf(escaped,sizeof(escaped),"\\u%04x",c);out_raw(o,escaped,6);}
    }
    size_t end=0;while(end<capacity && text[end])++end;
    out_raw(o,text+end-run,run);out_raw(o,"\"",1);
}
bool access_history_write_page(uint64_t keypad_filter,unsigned offset,access_history_write_fn write,void *ctx)
{
    if(!history.ready || !write)return false;
    // One page of decoded records plus read scratch, regardless of retention.
    struct {access_history_record_t records[HISTORY_EXPORT],scratch;uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE],order[ACCESS_HISTORY_MAX];} *page=malloc(sizeof(*page));
    if(!page)return false;
    access_history_record_t *const records=page->records;
    xSemaphoreTake(history.lock,portMAX_DELAY);
    const unsigned retention=history.retention;
    const unsigned count=(unsigned)access_history_retained(history.slots,history.serial,retention,page->order);
    unsigned matched=0,exported=0;bool read_error=false;nvs_handle_t nvs;
    const bool readable=count && nvs_open_from_partition("config","history",NVS_READONLY,&nvs)==ESP_OK;
    if(count && !readable)read_error=true;
    for(unsigned i=0;readable && i<count;i++){
        const bool wanted=matched>=offset && exported<HISTORY_EXPORT;
        if(!keypad_filter && !wanted){++matched;continue;}
        access_history_record_t *v=wanted?&records[exported]:&page->scratch;
        if(!read_slot(nvs,page->order[i],page->wire,v)){read_error=true;continue;}
        if(keypad_filter && v->keypad!=keypad_filter)continue;
        if(wanted)++exported;
        ++matched;
    }
    if(readable)nvs_close(nvs);
    const bool storage_error=history.storage_error || read_error;
    const bool pending=uxQueueMessagesWaiting(history.queue)>0;
    unsigned available_mask=0;
    for(unsigned n=32,bit=1;n<=128;n*=2,bit<<=1)if(storage_budget(n))available_mask|=bit;
    xSemaphoreGive(history.lock);
    const unsigned next_offset = offset < matched && exported < matched - offset ? offset + exported : 0;
    history_out_t o={.write=write,.ctx=ctx,.ok=true};
    OUT_LITERAL(&o,"{\"events\":[");
    for(unsigned i=0;i<exported;i++){
        const access_history_record_t *v=&records[i];
        out_fmt(&o,"%s{\"id\":\"%" PRIu64 "\",\"boot_id\":\"%016" PRIx64 "\",",i?",":"",v->history_id,v->boot_id);
        if(v->manual_test)OUT_LITERAL(&o,"\"keypad\":null,\"source\":\"manual_test\",");
        else out_fmt(&o,"\"keypad\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"source\":\"credential\",",(unsigned)(v->keypad>>40)&255u,(unsigned)(v->keypad>>32)&255u,(unsigned)(v->keypad>>24)&255u,(unsigned)(v->keypad>>16)&255u,(unsigned)(v->keypad>>8)&255u,(unsigned)v->keypad&255u);
        out_fmt(&o,"\"generation\":%" PRIu32 ",\"sequence\":%" PRIu64 ",\"uptime_ms\":%" PRIu64 ",\"time_valid\":%s,\"wall_time_ms\":%" PRId64 ","
                "\"method\":%u,\"reference\":%" PRIu32 ",\"decision\":%u,\"action_count\":%u,\"action_failed\":%s,\"name\":",
                v->generation,v->sequence,v->uptime_ms,v->time_valid?"true":"false",v->wall_time_ms,
                (unsigned)v->method,v->reference,(unsigned)v->decision,(unsigned)v->action_count,v->failed?"true":"false");
        out_string(&o,v->label,sizeof(v->label));OUT_LITERAL(&o,",\"actions\":");out_string(&o,v->actions,sizeof(v->actions));
        char ids[64]="",outcomes[24]="";size_t a_ids=0,a_out=0;
        if(v->action_ids_known)for(size_t a=0;a<4 && a<v->action_count;a++){
            a_ids+=(size_t)snprintf(ids+a_ids,sizeof(ids)-a_ids,"%s%" PRIu32,a?",":"",v->action_ids[a]);
            a_out+=(size_t)snprintf(outcomes+a_out,sizeof(outcomes)-a_out,"%s%u",a?",":"",(unsigned)v->action_outcomes[a]);
        }
        out_fmt(&o,",\"action_ids\":[%s],\"action_outcomes\":[%s],\"action_ids_known\":%s}",ids,outcomes,v->action_ids_known?"true":"false");
    }
    free(page);
    OUT_LITERAL(&o,"],\"available_retention\":[");
    for(unsigned n=32,bit=1,first=1;n<=128;n*=2,bit<<=1)if(available_mask&bit){out_fmt(&o,"%s%u",first?"":",",n);first=0;}
    out_fmt(&o,"],\"retention\":%u,\"count\":%u,\"total\":%u,\"offset\":%u,\"next_offset\":%u,\"export_limit\":%u,\"dropped\":%" PRIu32 ",\"storage_error\":%s,\"pending_save\":%s}",
            retention,count,matched,offset,next_offset,(unsigned)HISTORY_EXPORT,(uint32_t)__atomic_load_n(&history.dropped,__ATOMIC_RELAXED),
            storage_error?"true":"false",pending?"true":"false");
    return o.ok;
}
