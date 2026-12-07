#!/usr/bin/env python3
"""Measure peak cJSON allocations on the real Touch snapshot and progress builders."""
from pathlib import Path
import subprocess
import sys
import tempfile

from test_gpio_lifecycle import extract_function

root = Path(__file__).resolve().parents[2]
components = root / "components"
touch = components / "touch_manager"
source = (touch / "touch_manager.c").read_text()
state = source[source.index("#define NEARBY_MAX"):source.index("} state;") + len("} state;")]
adapter = "\n".join(extract_function(source, signature) for signature in (
    "static size_t connected_count(", "static void address_string(",
    "cJSON *touch_manager_export(", "cJSON *touch_manager_export_progress("))

shim = r'''
#include "touch_manager.h"
#include "touch_cloud.h"
#include "touch_store.h"
#include "skac_touch.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *SemaphoreHandle_t;
typedef struct {uint8_t type, val[6];} ble_addr_t;
#define CONFIG_BT_NIMBLE_MAX_CONNECTIONS 3
#define portMAX_DELAY 99
static bool locked;
static void xSemaphoreTake(SemaphoreHandle_t mutex, int timeout)
{ assert(mutex && !locked && timeout==portMAX_DELAY); locked=true; }
static void xSemaphoreGive(SemaphoreHandle_t mutex)
{ assert(mutex && locked); locked=false; }
static uint64_t now_ms(void) { return 60000; }
// Called after the Touch lock is released, like any access-manager call.
static bool access_manager_keypad_suspended(const uint8_t mac[6]) { assert(mac && !locked); return mac[0] & 1; }
'''

test = r'''
typedef union {max_align_t align; size_t bytes;} block_t;
static size_t live, peak, calls, fail_at;

static void *tracked_malloc(size_t size)
{
    assert(!locked);
    if (++calls==fail_at) return NULL;
    block_t *block=malloc(sizeof(*block)+size);
    assert(block);
    block->bytes=size;
    live+=size;
    if(live>peak)peak=live;
    return block+1;
}

static void tracked_free(void *ptr)
{
    if(!ptr)return;
    block_t *block=(block_t *)ptr-1;
    assert(live>=block->bytes);
    live-=block->bytes;
    free(block);
}

static size_t peak_response(cJSON *(*export)(void), bool compact, size_t *wire_bytes)
{
    assert(!live);
    peak=0;calls=0;
    cJSON *root=export();
    assert(root);
    const cJSON *progress=cJSON_GetObjectItemCaseSensitive(root,"progress_only");
    assert(cJSON_IsTrue(progress)==compact);
    if(compact) {
        assert(root->child && !cJSON_GetObjectItemCaseSensitive(root,"keypads"));
        assert(!cJSON_GetObjectItemCaseSensitive(root,"nearby") &&
               !cJSON_GetObjectItemCaseSensitive(root,"ble_scan") &&
               !cJSON_GetObjectItemCaseSensitive(root,"events"));
        assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"account_loading"))==state.account_loading);
        assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"pairing"))==state.pairing);
        assert(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root,"pair_step"))==state.pair_step);
        assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"pair_status")),state.pair_status));
    } else {
        assert(cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(root,"events")));
        assert(cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(root,"nearby")));
        assert(cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(root,"keypads")));
        assert(cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(root,"ble_scan")));
    }
    char *wire=cJSON_PrintUnformatted(root);
    assert(wire);
    *wire_bytes=strlen(wire);
    cJSON_Delete(root);
    cJSON_free(wire);
    assert(!live);
    return peak;
}

static void compare(const char *scenario)
{
    size_t before_bytes, after_bytes;
    const size_t before=peak_response(touch_manager_export,false,&before_bytes);
    const size_t after=peak_response(touch_manager_export_progress,true,&after_bytes);
    assert(after<before/2 && after_bytes<before_bytes/2);
    printf("%s: peak %zu -> %zu bytes, response %zu -> %zu bytes\n",
           scenario,before,after,before_bytes,after_bytes);
}

int main(void)
{
    cJSON_Hooks hooks={tracked_malloc,tracked_free};
    cJSON_InitHooks(&hooks);
    state.mutex=&state;
    state.ready=true;
    state.account_loading=true;
    strcpy(state.pair_status,"Loading your devices…");
    compare("empty login");

    state.account_loading=false;
    state.account_ready=state.pairing=true;
    state.pair_step=3;
    strcpy(state.pair_status,"Discovering keypad services");
    state.keypad_count=TOUCH_KEYPADS_MAX;
    for(size_t i=0;i<state.keypad_count;i++){
        state.keypads[i].record.mac[0]=(uint8_t)(i+1);
        strcpy(state.keypads[i].record.name,"Paired fixture");
    }
    state.nearby_count=state.device_count=NEARBY_MAX;
    for(size_t i=0;i<state.nearby_count;i++){
        state.nearby[i].address.val[0]=(uint8_t)(i+1);
        state.devices[i].mac[0]=(uint8_t)(i+1);
        strcpy(state.devices[i].name,"Nearby fixture");
    }
    state.event_count=EVENTS_MAX;
    for(size_t i=0;i<state.event_count;i++){
        state.events[i].sequence=(uint32_t)(i+1);
        state.events[i].event.method=SKAC_TOUCH_FINGERPRINT;
        strcpy(state.events[i].name,"Paired fixture");
    }
    compare("populated pairing");

    calls=0;
    cJSON_Delete(touch_manager_export_progress());
    const size_t allocations=calls;
    for(fail_at=1;fail_at<=allocations;fail_at++){
        calls=0;
        assert(!touch_manager_export_progress() && !live && !locked);
    }
    fail_at=0;

    state.pairing=false;
    size_t ignored;
    const size_t baseline=peak_response(touch_manager_export,false,&ignored);
    assert(peak_response(touch_manager_export_progress,false,&ignored)==baseline);
    cJSON_InitHooks(NULL);
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="skac-touch-progress-") as directory:
    path = Path(directory) / "touch_progress.c"
    executable = path.with_suffix("")
    json = Path(sys.argv[1]) / "cJSON"
    path.write_text(shim + state + adapter + test)
    includes = [touch, touch / "include", components / "skac_config/include",
                components / "skac_crypto/include", components / "skac_touch/include",
                root / "tests/host/web_shim", json]
    subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-deprecated-declarations",
         "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
         *["-I" + str(directory) for directory in includes],
         str(path), str(json / "cJSON.c"), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
