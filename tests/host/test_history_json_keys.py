#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the native history JSON export and its cJSON ownership rules."""
from pathlib import Path
import subprocess
import sys
import tempfile

from test_gpio_lifecycle import extract_function

root = Path(__file__).resolve().parents[2]
history = root / "components/access_history"
native = (history / "access_history_native.c").read_text()
if "static cJSON *history_json_add(" not in native:
    raise SystemExit("native history JSON helper is not ready")
adapter = "\n".join(extract_function(native, signature) for signature in (
    "static cJSON *history_json_add(", "cJSON *access_history_export_for(",
))

shim = r'''
#define ESP_PLATFORM 1
#include "access_history.h"
#include "cJSON.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { portMAX_DELAY=99, MALLOC_CAP_8BIT=1 };
enum { HISTORY_EXPORT=8 };
typedef int QueueHandle_t;
typedef bool *SemaphoreHandle_t;
static bool mutex, io, mutate_on_unlock;
static unsigned mutations;
static size_t fail_json_at, json_allocations;
static access_history_record_t fixture[16];
static size_t fixture_count;
static access_history_ring_t *mutable_ring;

static void xSemaphoreTake(SemaphoreHandle_t lock, int timeout)
{ assert(timeout==portMAX_DELAY && !*lock); *lock=true; }
static void xSemaphoreGive(SemaphoreHandle_t lock)
{
    assert(*lock); *lock=false;
    if(lock==&mutex && mutate_on_unlock){
        mutate_on_unlock=false; ++mutations;
        mutable_ring->records[mutable_ring->count-1].label[0]='X';
        mutable_ring->records[mutable_ring->count-1].history_id=9999;
    }
}
static bool memory_budget(unsigned retention) { return retention>=32 && retention<=128; }
static bool storage_budget(unsigned retention) { return memory_budget(retention); }
static void *json_malloc(size_t size)
{
    if(++json_allocations==fail_json_at)return NULL;
    return malloc(size);
}
static void json_free(void *ptr) { free(ptr); }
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
static void assert_const_keys(const cJSON *node)
{
    for(const cJSON *child=node?node->child:NULL;child;child=child->next){
        assert(!(child->type & cJSON_IsReference));
        if(cJSON_IsObject(node))assert(child->string && (child->type & cJSON_StringIsConst));
        else assert(cJSON_IsArray(node) && !child->string);
        if(cJSON_IsObject(child) || cJSON_IsArray(child))assert_const_keys(child);
    }
}
static void setup(void)
{
    memset(&history,0,sizeof(history));fixture_count=0;mutations=0;
    history.mutex=&mutex;history.io=&io;history.ready=true;history.storage_error=true;
    history.dirty=true;history.dropped=5;
    history.ring=malloc(access_history_ring_bytes(64));assert(history.ring);
    mutable_ring=history.ring;
    access_history_ring_init(history.ring,64);
    add_event(1,0x010203040506,false);add_event(2,0,true);
    add_event(3,0x010203040506,false);add_event(4,0x212223242526,false);
    for(uint64_t id=5;id<=11;id++)add_event(id,0x010203040506,false);
    for(size_t i=0;i<fixture_count;i++)assert(access_history_ring_append(history.ring,&fixture[i]));
}
static void teardown(void)
{ assert(!mutex && !io);free(history.ring);history.ring=NULL; }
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
    cJSON *root=access_history_export_for(0,0);assert(root);assert_const_keys(root);
    assert(cJSON_IsArray(field(root,"events")) && cJSON_GetArraySize(field(root,"events"))==8);
    assert(cJSON_GetNumberValue(field(root,"retention"))==64);
    assert(cJSON_GetNumberValue(field(root,"count"))==11);
    assert(cJSON_GetNumberValue(field(root,"total"))==11);
    assert(cJSON_GetNumberValue(field(root,"offset"))==0);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==8);
    assert(cJSON_IsTrue(field(root,"storage_error"))&&cJSON_IsTrue(field(root,"pending_save")));
    assert(cJSON_GetNumberValue(field(root,"dropped"))==5);
    const cJSON *events=field(root,"events");
    check_event(cJSON_GetArrayItem(events,0),"11","01:02:03:04:05:06","credential");
    check_event(cJSON_GetArrayItem(events,7),"4","21:22:23:24:25:26","credential");
    cJSON_Delete(root);

    root=access_history_export_for(0x010203040506,8);assert(root);assert_const_keys(root);
    assert(cJSON_GetNumberValue(field(root,"total"))==9);
    assert(cJSON_GetNumberValue(field(root,"offset"))==8);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==0);
    events=field(root,"events");assert(cJSON_GetArraySize(events)==1);
    check_event(cJSON_GetArrayItem(events,0),"1","01:02:03:04:05:06","credential");
    cJSON_Delete(root);

    root=access_history_export_for(0x010203040506,0);assert(root);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==8);
    assert(cJSON_GetArraySize(field(root,"events"))==8);
    cJSON_Delete(root);
    root=access_history_export_for(0,8);assert(root);
    assert(cJSON_GetNumberValue(field(root,"next_offset"))==0);
    events=field(root,"events");assert(cJSON_GetArraySize(events)==3);
    check_event(cJSON_GetArrayItem(events,1),"2",NULL,"manual_test");
    cJSON_Delete(root);
}
static void test_snapshot_after_unlock(void)
{
    mutate_on_unlock=true;
    cJSON *root=access_history_export_for(0,0);assert(root&&mutations==1);
    assert_const_keys(root);
    const cJSON *last=cJSON_GetArrayItem(field(root,"events"),0);
    assert(!strcmp(cJSON_GetStringValue(field(last,"id")),"11"));
    assert(!strcmp(cJSON_GetStringValue(field(last,"name")),"Door 🗝"));
    char *wire=cJSON_PrintUnformatted(root);assert(wire);
    cJSON_Delete(root);
    cJSON *parsed=cJSON_Parse(wire);assert(parsed);
    check_event(cJSON_GetArrayItem(field(parsed,"events"),0),"11","01:02:03:04:05:06","credential");
    cJSON_Delete(parsed);cJSON_free(wire);
}
static void test_oom_cleanup(void)
{
    json_allocations=0;fail_json_at=0;
    cJSON *root=access_history_export_for(0,0);assert(root);
    const size_t count=json_allocations;cJSON_Delete(root);assert(count>0);
    for(fail_json_at=1;fail_json_at<=count;fail_json_at++){
        json_allocations=0;assert(!access_history_export_for(0,0));
        assert(!mutex&&!io);
    }
    fail_json_at=0;json_allocations=0;
    root=access_history_export_for(0,0);assert(root);cJSON_Delete(root);
}
int main(void)
{
    cJSON_Hooks hooks={json_malloc,json_free};cJSON_InitHooks(&hooks);
    setup();test_wire_and_pagination();test_snapshot_after_unlock();test_oom_cleanup();
    teardown();cJSON_InitHooks(NULL);
    puts("PASS history JSON: constant keys, owned text, wire compatibility, filters/pages, snapshot isolation, OOM cleanup");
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
