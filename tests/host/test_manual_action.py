#!/usr/bin/env python3
"""Run the extracted native saved-action test handler with synthetic providers."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/access_manager/access_manager.c"
BUILD = ROOT / "build/host"


def extract_function(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"production function signature missing: {signature}")
    opening = source.find("{", start)
    depth = 0
    quote = None
    escaped = line_comment = block_comment = False
    index = opening
    while index < len(source):
        ch = source[index]
        following = source[index + 1] if index + 1 < len(source) else ""
        if line_comment:
            if ch == "\n":
                line_comment = False
        elif block_comment:
            if ch == "*" and following == "/":
                block_comment = False
                index += 1
        elif quote:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                quote = None
        elif ch == "/" and following == "/":
            line_comment = True
            index += 1
        elif ch == "/" and following == "*":
            block_comment = True
            index += 1
        elif ch in ('"', "'"):
            quote = ch
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
        index += 1
    raise AssertionError(f"unterminated production function: {signature}")


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "access_settings.h"
#include "access_expand.h"
#include "access_history.h"
#include "skac_executor.h"
#include "skac_hardware.h"
#include "cJSON.h"

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NO_MEM 0x105
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
typedef struct { bool busy; } fake_sem_t;
typedef fake_sem_t *SemaphoreHandle_t;
static int xSemaphoreTake(SemaphoreHandle_t sem,uint32_t wait){(void)wait;if(!sem||sem->busy)return 0;sem->busy=true;return pdTRUE;}
static void xSemaphoreGive(SemaphoreHandle_t sem){assert(sem&&sem->busy);sem->busy=false;}
typedef struct {
    uint64_t seen_ms;
    int64_t wall_time_ms;
    uint64_t keypad;
    uint32_t generation, credential_id;
    uint8_t method;
    bool wall_time_available, manual_test;
} dispatch_context_t;
static struct {
    SemaphoreHandle_t mutex, edits;
    access_settings_t settings;
    skac_executor_t executor;
    uint64_t boot, sequence;
    dispatch_context_t dispatch;
    bool ready, storage_error, updating;
} app;
static fake_sem_t mutex_sem, edits_sem;
static bool manual_running;
static bool output_levels[SKAC_MAX_OUTPUTS], output_logical[128];
static size_t output_count;
static bool mqtt_accepted, provider_accepts=true;
static size_t mqtt_calls, history_calls;
static access_history_record_t stored_records[32];
static access_history_ring_t *history_ring;
static bool fail_plan_calloc;
static void *manual_plan_calloc(size_t n,size_t size){if(fail_plan_calloc)return NULL;return calloc(n,size);}
#define calloc manual_plan_calloc
static uint64_t now_ms(void){return 100;}
static bool output_provider(void *context,uint8_t index,bool active)
{
    (void)context;
    if (manual_running) assert(mutex_sem.busy && edits_sem.busy);
    assert(index<SKAC_MAX_OUTPUTS&&output_count<128);
    output_logical[output_count++]=active;
    output_levels[index]=active!=app.settings.hardware.outputs[index].active_low;
    return provider_accepts;
}
static bool mqtt_provider(void *context,uint16_t reference,skac_event_id_t event,uint64_t revision)
{
    (void)context;(void)event;
    assert(manual_running && mutex_sem.busy && !edits_sem.busy);
    assert(reference==9&&revision==app.settings.revision);
    ++mqtt_calls;
    return mqtt_accepted;
}
static unsigned http_calls;
static bool http_provider(void *context,uint16_t reference,skac_event_id_t event,uint64_t revision)
{
    (void)context;
    assert(reference==1 && event.sequence && revision==app.settings.revision);
    assert(manual_running && mutex_sem.busy && !edits_sem.busy);
    ++http_calls;
    return provider_accepts;
}
static const skac_action_providers_t providers={.write_output=output_provider,
    .enqueue_mqtt=mqtt_provider,.enqueue_http=http_provider};
static bool action_name_alloc_fail;
static void *json_malloc(size_t n){if(action_name_alloc_fail)return NULL;return malloc(n);}
static void json_free(void *p){free(p);}
bool access_history_record(const access_history_record_t *record){if(history_calls<32)stored_records[history_calls]=*record;++history_calls;return history_ring&&access_history_ring_append(history_ring,record);}
skac_hardware_policy_t skac_hardware_native_policy(uint64_t declared,uint64_t reserved,bool confirmed){return (skac_hardware_policy_t){.target=SKAC_TARGET_ESP32C3,.valid_gpio_mask=UINT64_MAX,.output_gpio_mask=UINT64_MAX,.module_declared_mask=declared,.extra_reserved_mask=reserved,.module_confirmed=confirmed};}
skac_result_t skac_hardware_validate(const skac_config_t *config,const skac_hardware_policy_t *policy,skac_pin_error_t *error){if(error)*error=(skac_pin_error_t){.reason=SKAC_PIN_OK,.gpio=-1};if(!config||!policy||config->target!=policy->target)return SKAC_INVALID;return skac_config_validate(config);}
static void history_action_append(char *out,size_t capacity,size_t *used,const skac_action_t *action);
'''

TESTS = r'''
static cJSON *request(uint32_t id,uint32_t revision,bool confirm){cJSON *r=cJSON_CreateObject();assert(r);assert(cJSON_AddNumberToObject(r,"id",id));assert(cJSON_AddNumberToObject(r,"revision",revision));assert(cJSON_AddBoolToObject(r,"confirm",confirm));return r;}
static esp_err_t call_test(const cJSON *request, cJSON **feedback, const char **error)
{
    const bool edits_was_busy = edits_sem.busy;
    assert(!mutex_sem.busy && !manual_running);
    manual_running = true;
    const esp_err_t result = access_manager_test_action(request, feedback, error);
    manual_running = false;
    assert(!mutex_sem.busy && edits_sem.busy == edits_was_busy);
    return result;
}
static esp_err_t run_test(uint32_t id,uint32_t revision,bool confirm,cJSON **feedback,const char **error){cJSON *r=request(id,revision,confirm);esp_err_t result=call_test(r,feedback,error);cJSON_Delete(r);return result;}
static void fixture(skac_action_t action,bool has_output,bool active_low){
 memset(&app,0,sizeof(app));memset(output_levels,0,sizeof(output_levels));memset(output_logical,0,sizeof(output_logical));output_count=0;mqtt_calls=history_calls=0;mqtt_accepted=true;provider_accepts=true;fail_plan_calloc=false;action_name_alloc_fail=false;
 mutex_sem=(fake_sem_t){0};edits_sem=(fake_sem_t){0};app.mutex=&mutex_sem;app.edits=&edits_sem;app.ready=true;app.boot=99;app.settings.revision=7;
 skac_config_defaults(SKAC_TARGET_ESP32C3,&app.settings.hardware);app.settings.hardware.generation=5;app.settings.hardware.output_count=has_output?1:0;
 app.settings.hardware.outputs[0]=(skac_output_t){.gpio=3,.active_low=active_low};strcpy(app.settings.hardware.outputs[0].name,"Front Relay");
 app.settings.core.policy.hardware_generation=5;app.settings.core.policy.action_count=1;app.settings.core.policy.output_count=has_output?1:0;app.settings.core.policy.actions[0]=action;
 strcpy(app.settings.actions[0].name,"Front Door");
 assert(skac_executor_init(&app.executor,app.boot)==SKAC_OK);
 const uint64_t declared=has_output?(UINT64_C(1)<<3):0;
 skac_hardware_policy_t hp=skac_hardware_native_policy(declared,0,true);
 assert(skac_executor_configure(&app.executor,&app.settings.hardware,&hp,app.settings.revision,&providers)==SKAC_OK);
 assert(skac_executor_arm(&app.executor)==SKAC_OK);
 output_count=0;
 if(!history_ring){history_ring=malloc(access_history_ring_bytes(32));}
 assert(history_ring);access_history_ring_init(history_ring,32);
}
static void check_rejected_request(void){
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,false);
 cJSON *fb=NULL;const char *err=NULL;assert(run_test(42,7,false,&fb,&err)==ESP_ERR_INVALID_ARG&&!fb&&err&&output_count==0&&history_calls==0);
 cJSON *extra=request(42,7,true);assert(cJSON_AddNumberToObject(extra,"draft",1));assert(call_test(extra,&fb,&err)==ESP_ERR_INVALID_ARG&&!fb&&output_count==0);cJSON_Delete(extra);
 assert(run_test(42,6,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==0);
 assert(run_test(43,7,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==0);
 assert(xSemaphoreTake(app.edits,0)==pdTRUE);
 assert(run_test(42,7,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==0);
 xSemaphoreGive(app.edits);
}
static void check_gpio_actions(void){
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,true);
 cJSON *fb=NULL;const char *err=NULL;assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb);assert(output_count==1&&output_logical[0]&& !output_levels[0]&&app.executor.outputs[0].active&&app.settings.revision==7);assert(stored_records[0].manual_test&&stored_records[0].action_outcomes[0]==1&&strcmp(stored_records[0].actions,"Front Door [ON]")==0);cJSON_Delete(fb);
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb);assert(output_count==1&&history_calls==2);cJSON_Delete(fb);
 strcpy(app.settings.actions[0].name,"Renamed later");app.settings.core.policy.actions[0].kind=SKAC_ACTION_SET_INACTIVE;assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb);assert(output_count==2&&!output_logical[1]&&output_levels[0]&&!app.executor.outputs[0].active&&app.settings.revision==7);assert(strcmp(stored_records[0].actions,"Front Door [ON]")==0);cJSON_Delete(fb);

 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_TOGGLE,.output_index=0},true,false);
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&app.executor.outputs[0].active);cJSON_Delete(fb);
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&!app.executor.outputs[0].active);cJSON_Delete(fb);

 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_PULSE,.output_index=0,.pulse_ms=50},true,false);
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&app.executor.outputs[0].active&&app.executor.outputs[0].pulse_deadline_ms==150);cJSON_Delete(fb);
 assert(skac_executor_tick(&app.executor,150)==SKAC_OK&&!app.executor.outputs[0].active);
}
static void check_blocked_audit(void){
 cJSON *fb=NULL;const char *err=NULL;
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0,.disabled=true},true,false);
 assert(run_test(42,7,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==1&&output_count==0);
 assert(stored_records[0].manual_test&&stored_records[0].decision==0&&stored_records[0].failed&&stored_records[0].action_count==1&&stored_records[0].action_ids_known&&stored_records[0].action_ids[0]==42&&stored_records[0].action_outcomes[0]==0&&!stored_records[0].keypad&&!stored_records[0].generation&&!stored_records[0].method&&!stored_records[0].reference);
 uint8_t wire[ACCESS_HISTORY_RECORD_WIRE_SIZE];access_history_record_t decoded={0};assert(access_history_record_encode(&history_ring->records[0],wire,sizeof(wire)));assert(access_history_record_decode(wire,sizeof(wire),&decoded)&&decoded.manual_test&&decoded.action_outcomes[0]==0);
 const uint32_t old_revision=app.settings.revision;strcpy(app.settings.actions[0].name,"Renamed later");assert(strcmp(stored_records[0].actions,"Front Door [ON]")==0&&app.settings.revision==old_revision);

 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,false);app.settings.hardware.outputs[0].disabled=true;
 assert(run_test(42,7,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==1&&output_count==0);
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,false);app.executor.fault=true;
 assert(run_test(42,7,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==1&&output_count==0);
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,false);app.updating=true;
 assert(run_test(42,7,true,&fb,&err)==ESP_ERR_INVALID_STATE&&!fb&&history_calls==1&&output_count==0);
}
static void check_mqtt_and_provider_failure(void){
 cJSON *fb=NULL;const char *err=NULL;fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_MQTT,.mqtt_reference=9},false,false);
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&mqtt_calls==1&&stored_records[0].action_outcomes[0]==3&&!stored_records[0].failed);cJSON_Delete(fb);
 mqtt_accepted=false;assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&stored_records[1].action_outcomes[0]==4&&stored_records[1].failed);cJSON_Delete(fb);
 // Executor rejection after the early edit release must still unlock exactly once.
 app.settings.core.policy.actions[0].mqtt_reference=0;
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&mqtt_calls==2&&history_calls==3);
 assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(fb,"success")));
 assert(stored_records[2].manual_test&&stored_records[2].action_outcomes[0]==0&&stored_records[2].failed);
 cJSON_Delete(fb);
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,false);
 // Force an executor-provider failure and verify the saved action remains an ALLOW attempt with outcome 5.
 provider_accepts=false;
 assert(run_test(42,7,true,&fb,&err)==ESP_OK&&fb&&stored_records[0].decision==1&&stored_records[0].action_outcomes[0]==5&&stored_records[0].failed);cJSON_Delete(fb);
}
static void check_http(void){
 cJSON *fb=NULL;const char *err=NULL;
 fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_HTTP,.http_reference=1},false,false);
 assert(run_test(42,7,false,&fb,&err)==ESP_ERR_INVALID_ARG && !http_calls);
 assert(run_test(42,7,true,&fb,&err)==ESP_OK && fb && http_calls==1);
 assert(stored_records[0].manual_test && !stored_records[0].failed &&
        stored_records[0].action_outcomes[0]==SKAC_ACTION_HTTP_QUEUED);
 cJSON_Delete(fb);
 provider_accepts=false;
 assert(run_test(42,7,true,&fb,&err)==ESP_OK && fb && http_calls==2);
 assert(stored_records[1].failed && stored_records[1].action_outcomes[0]==SKAC_ACTION_HTTP_DROPPED);
 assert(output_count==0 && mqtt_calls==0);
 cJSON_Delete(fb);
}
static void check_allocation_failures(void){
 cJSON *fb=NULL;const char *err=NULL;fixture((skac_action_t){.id=42,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=0},true,false);
 fail_plan_calloc=true;assert(run_test(42,7,true,&fb,&err)==ESP_ERR_NO_MEM&&!fb&&output_count==0&&history_calls==0);fail_plan_calloc=false;
 cJSON *r=request(42,7,true);cJSON_Hooks hooks={.malloc_fn=json_malloc,.free_fn=json_free};cJSON_InitHooks(&hooks);action_name_alloc_fail=true;
 assert(call_test(r,&fb,&err)==ESP_ERR_NO_MEM&&!fb&&output_count==0&&history_calls==0);
 action_name_alloc_fail=false;cJSON_InitHooks(NULL);cJSON_Delete(r);
}
int main(void){
 check_http();check_rejected_request();check_gpio_actions();check_blocked_audit();check_mqtt_and_provider_failure();check_allocation_failures();
 puts("PASS extracted production manual action handler: saved-ID/revision gate, synthetic executor/GPIO/MQTT, blocked audit and pre-effect allocation failures");
 return 0;
}
'''


def main() -> None:
    source = SOURCE.read_text()
    wall_time = extract_function(source, "static bool capture_wall_time(")
    handler = extract_function(source, "esp_err_t access_manager_test_action(")
    formatter = extract_function(source, "static void history_action_append(char *out, size_t capacity, size_t *used,")
    if "cJSON_GetArraySize(request)!=3" not in handler or ".manual_test=true" not in handler:
        raise AssertionError("production handler lost strict saved-action request or manual origin checks")
    cache = (BUILD / "CMakeCache.txt").read_text()
    match = re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE)
    if not match:
        raise AssertionError("host build cache lacks the pinned cJSON source path")
    json_include = Path(match.group(1)) / "cJSON"
    program = PRELUDE + "\n" + wall_time + "\n" + handler + "\n" + formatter + "\n" + TESTS
    with tempfile.TemporaryDirectory(prefix="skac-manual-action-") as tmp:
        c_path = Path(tmp) / "test_manual_action.c"
        binary = Path(tmp) / "test_manual_action"
        c_path.write_text(program)
        includes = [
            ROOT / "components/access_manager/include",
            ROOT / "components/access_history/include",
            ROOT / "components/skac_config/include",
            ROOT / "components/skac_access/include",
            ROOT / "components/skac_access/private_include",
            ROOT / "components/skac_hardware/include",
            ROOT / "components/skac_executor/include",
            json_include,
        ]
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined"]
        for include in includes:
            command += ["-I", str(include)]
        command += [
            str(c_path),
            str(ROOT / "components/access_history/access_history.c"),
            str(BUILD / "libaccess_settings.a"),
            str(BUILD / "libskac_executor.a"),
            str(BUILD / "libskac_access.a"),
            str(BUILD / "libskac_config.a"),
            str(BUILD / "libskac_json.a"),
            "-lm", "-o", str(binary),
        ]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
