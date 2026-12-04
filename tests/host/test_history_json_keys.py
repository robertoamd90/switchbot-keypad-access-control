#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the native streamed history JSON page writer."""
from pathlib import Path
import subprocess
import sys
import tempfile

from test_gpio_lifecycle import extract_function

root = Path(__file__).resolve().parents[2]
history = root / "components/access_history"
native = (history / "access_history_native.c").read_text()
writer = native[native.index("typedef struct {access_history_write_fn"):native.index("bool access_history_write_page(")]
adapter = "\n".join(extract_function(native, signature) for signature in (
    "static void slot_key(", "static bool read_slot(",
)) + "\n" + writer + extract_function(native, "bool access_history_write_page(")

shim = r'''
#define ESP_PLATFORM 1
#include "access_history.h"
#include "cJSON.h"
#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { portMAX_DELAY=99, NVS_READONLY=0 };
enum { HISTORY_EXPORT=8 };
typedef int nvs_handle_t;
typedef int QueueHandle_t;
typedef bool *SemaphoreHandle_t;
static bool lock, mutate_on_unlock;
static unsigned mutations, reads;
static size_t fail_write_at, writes, queued;
static char page_json[8192];
static size_t page_used;
static access_history_record_t fixture[16];
static size_t fixture_count;
static uint8_t store[ACCESS_HISTORY_MAX][ACCESS_HISTORY_RECORD_WIRE_SIZE];

static void xSemaphoreTake(SemaphoreHandle_t held, int timeout)
{ assert(timeout==portMAX_DELAY && !*held); *held=true; }
static void xSemaphoreGive(SemaphoreHandle_t held)
{
    assert(*held); *held=false;
    if(mutate_on_unlock){
        // Flash changes after unlock must not alter the exported snapshot.
        mutate_on_unlock=false; ++mutations;
        memset(store[11],0xff,sizeof(store[11]));
    }
}
static unsigned uxQueueMessagesWaiting(QueueHandle_t queue) { assert(queue==1); return (unsigned)queued; }
static esp_err_t nvs_open_from_partition(const char *partition,const char *ns,int mode,nvs_handle_t *out)
{ assert(lock && !strcmp(partition,"config") && !strcmp(ns,"history") && mode==NVS_READONLY); *out=1; return ESP_OK; }
static void nvs_close(nvs_handle_t nvs) { assert(nvs==1 && lock); }
static esp_err_t nvs_get_blob(nvs_handle_t nvs,const char *key,void *out,size_t *size)
{
    unsigned slot;
    assert(nvs==1 && lock && sscanf(key,"r%u",&slot)==1 && slot<ACCESS_HISTORY_MAX && *size==ACCESS_HISTORY_RECORD_WIRE_SIZE);
    ++reads;
    memcpy(out,store[slot],ACCESS_HISTORY_RECORD_WIRE_SIZE);
    return ESP_OK;
}
static bool storage_budget(unsigned retention) { return retention>=32 && retention<=64; }
static bool collect(const char *data,size_t size,void *ctx)
{
    assert(ctx==page_json && !lock && size);
    if(++writes==fail_write_at)return false;
    assert(page_used+size<sizeof(page_json));
    memcpy(page_json+page_used,data,size);page_used+=size;page_json[page_used]=0;return true;
}
static cJSON *export_page(uint64_t keypad,unsigned offset)
{
    page_used=0;writes=0;page_json[0]=0;
    if(!access_history_write_page(keypad,offset,collect,page_json))return NULL;
    cJSON *root=cJSON_Parse(page_json);assert(root);return root;
}
'''

state = native[native.index("static struct {"):native.index("} history;")+len("} history;")]

checks = r'''
static void add_event(uint64_t id,uint64_t keypad,bool manual)
{
    access_history_record_t *v=&fixture[fixture_count++];
    *v=(access_history_record_t){.history_id=id,.boot_id=0x1234,.sequence=id+10,
        .keypad=keypad,.uptime_ms=id*100,.wall_time_ms=1700000000000LL+(int64_t)id,
        .generation=3,.reference=91,.method=2,.decision=1,.action_count=2,
        .failed=true,.time_valid=true,.action_ids_known=true,.manual_test=manual,
        .action_ids={7,8},.action_outcomes={1,4},.label="Door 🗝",
        .actions="Unlock, notify"};
    if(manual){
        v->generation=0;v->reference=0;v->method=0;v->decision=1;v->action_count=1;
        v->failed=false;v->action_ids[1]=0;v->action_outcomes[1]=0;
    }
}
static void setup(void)
{
    memset(&history,0,sizeof(history));fixture_count=0;mutations=0;
    history.lock=&lock;history.queue=1;history.ready=true;history.storage_error=true;
    history.retention=64;history.dropped=5;queued=1;
    add_event(1,0x010203040506,false);add_event(2,0,true);
    add_event(3,0x010203040506,false);add_event(4,0x212223242526,false);
    for(uint64_t id=5;id<=11;id++)add_event(id,0x010203040506,false);
    for(size_t i=0;i<fixture_count;i++){
        assert(access_history_record_encode(&fixture[i],store[fixture[i].history_id],ACCESS_HISTORY_RECORD_WIRE_SIZE));
        history.slots[fixture[i].history_id]=fixture[i].history_id;history.serial=fixture[i].history_id;
    }
}
static void teardown(void)
{ assert(!lock); }
static const cJSON *field(const cJSON *o,const char *name)
{ const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,name);assert(v);return v; }
static void check_event(const cJSON *event,const char *id,const char *keypad,const char *source)
{
    assert(cJSON_IsObject(event));
    assert(!strcmp(cJSON_GetStringValue(field(event,"id")),id));
    assert(!strcmp(cJSON_GetStringValue(field(event,"source")),source));
    const cJSON *key=field(event,"keypad");
    if(keypad){assert(cJSON_IsString(key)&&!strcmp(cJSON_GetStringValue(key),keypad));}
    else assert(cJSON_IsNull(key));
    assert(cJSON_IsString(field(event,"boot_id")));
    assert(cJSON_IsNumber(field(event,"generation")) &&
           cJSON_GetNumberValue(field(event,"generation"))==(!strcmp(source,"manual_test")?0:3));
    assert(cJSON_IsNumber(field(event,"sequence")));
    const bool manual=!strcmp(source,"manual_test");
    assert(cJSON_IsNumber(field(event,"method")) && cJSON_GetNumberValue(field(event,"method"))==(manual?0:2));
    assert(cJSON_IsNumber(field(event,"reference")) && cJSON_GetNumberValue(field(event,"reference"))==(manual?0:91));
    assert(cJSON_IsBool(field(event,"time_valid")) && cJSON_IsTrue(field(event,"time_valid")));
    assert(!strcmp(cJSON_GetStringValue(field(event,"name")),"Door 🗝"));
    assert(!strcmp(cJSON_GetStringValue(field(event,"actions")),"Unlock, notify"));
    assert(cJSON_IsArray(field(event,"action_ids")) && cJSON_GetArraySize(field(event,"action_ids"))==(manual?1:2));
    assert(cJSON_IsArray(field(event,"action_outcomes")) && cJSON_GetArraySize(field(event,"action_outcomes"))==(manual?1:2));
}
static void test_wire_and_pagination(void)
{
    reads=0;
    cJSON *root=export_page(0,0);assert(root);
    assert(reads==8);
    assert(cJSON_IsArray(field(root,"events")) && cJSON_GetArraySize(field(root,"events"))==8);
    assert(cJSON_GetNumberValue(field(root,"retention"))==64);
    assert(cJSON_GetNumberValue(field(root,"count"))==11);
    assert(cJSON_GetNumberValue(field(root,"total"))==11);
    assert(cJSON_GetNumberValue(field(root,"offset"))==0);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==8);
    assert(cJSON_IsTrue(field(root,"storage_error"))&&cJSON_IsTrue(field(root,"pending_save")));
    assert(cJSON_GetNumberValue(field(root,"dropped"))==5);
    assert(cJSON_GetArraySize(field(root,"available_retention"))==2);
    const cJSON *events=field(root,"events");
    check_event(cJSON_GetArrayItem(events,0),"11","01:02:03:04:05:06","credential");
    check_event(cJSON_GetArrayItem(events,7),"4","21:22:23:24:25:26","credential");
    cJSON_Delete(root);

    reads=0;
    root=export_page(0x010203040506,8);assert(root);
    assert(reads==11);
    assert(cJSON_GetNumberValue(field(root,"total"))==9);
    assert(cJSON_GetNumberValue(field(root,"offset"))==8);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==0);
    events=field(root,"events");assert(cJSON_GetArraySize(events)==1);
    check_event(cJSON_GetArrayItem(events,0),"1","01:02:03:04:05:06","credential");
    cJSON_Delete(root);

    root=export_page(0x010203040506,0);assert(root);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==8);
    assert(cJSON_GetArraySize(field(root,"events"))==8);
    cJSON_Delete(root);
    root=export_page(0,8);assert(root);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==0);
    events=field(root,"events");assert(cJSON_GetArraySize(events)==3);
    check_event(cJSON_GetArrayItem(events,1),"2",NULL,"manual_test");
    cJSON_Delete(root);
}
static void test_snapshot_after_unlock(void)
{
    mutate_on_unlock=true;
    cJSON *root=export_page(0,0);assert(root&&mutations==1);
    const cJSON *last=cJSON_GetArrayItem(field(root,"events"),0);
    assert(!strcmp(cJSON_GetStringValue(field(last,"id")),"11"));
    assert(!strcmp(cJSON_GetStringValue(field(last,"name")),"Door 🗝"));
    char *wire=cJSON_PrintUnformatted(root);assert(wire);
    cJSON_Delete(root);
    cJSON *parsed=cJSON_Parse(wire);assert(parsed);
    check_event(cJSON_GetArrayItem(field(parsed,"events"),0),"11","01:02:03:04:05:06","credential");
    cJSON_Delete(parsed);cJSON_free(wire);
    // The corrupted slot is now reported instead of being exported.
    history.storage_error=false;
    root=export_page(0,0);assert(root);
    assert(cJSON_IsTrue(field(root,"storage_error")));
    check_event(cJSON_GetArrayItem(field(root,"events"),0),"10","01:02:03:04:05:06","credential");
    cJSON_Delete(root);
    assert(access_history_record_encode(&fixture[10],store[11],ACCESS_HISTORY_RECORD_WIRE_SIZE));
}
static void test_escaping_and_write_failure(void)
{
    access_history_record_t odd=fixture[10];
    strcpy(odd.label,"Q\"\\ end");strcpy(odd.actions,"a\\\\b \"c\"");
    assert(access_history_record_encode(&odd,store[11],ACCESS_HISTORY_RECORD_WIRE_SIZE));
    cJSON *root=export_page(0,0);assert(root);
    const cJSON *last=cJSON_GetArrayItem(field(root,"events"),0);
    assert(!strcmp(cJSON_GetStringValue(field(last,"name")),"Q\"\\ end"));
    assert(!strcmp(cJSON_GetStringValue(field(last,"actions")),"a\\\\b \"c\""));
    cJSON_Delete(root);
    const size_t count=writes;assert(count>8);
    for(fail_write_at=1;fail_write_at<=count;fail_write_at++){
        page_used=0;writes=0;
        assert(!access_history_write_page(0,0,collect,page_json));assert(!lock);
    }
    fail_write_at=0;
    history.ready=false;page_used=0;writes=0;
    assert(!access_history_write_page(0,0,collect,page_json)&&writes==0);
    history.ready=true;
    assert(access_history_record_encode(&fixture[10],store[11],ACCESS_HISTORY_RECORD_WIRE_SIZE));
}
int main(void)
{
    setup();test_wire_and_pagination();test_snapshot_after_unlock();test_escaping_and_write_failure();
    teardown();
    puts("PASS history JSON: streamed page, escaping, wire compatibility, filters/pages, snapshot isolation, write failure");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="skac-history-json-") as tmp:
    path = Path(tmp) / "test_history_json.c"
    executable = path.with_suffix("")
    json = Path(sys.argv[1]) / "cJSON"
    path.write_text(shim + state + adapter + checks)
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-deprecated-declarations",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
        "-I" + str(history / "include"), "-I" + str(root / "components/skac_config/include"),
        "-I" + str(root / "tests/host/web_shim"), "-I" + str(json),
        str(path), str(history / "access_history.c"),
        str(root / "components/skac_config/skac_config.c"), str(json / "cJSON.c"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
