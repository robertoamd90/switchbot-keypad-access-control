#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Reproduce the manual MQTT edit-gate race against production functions."""
from pathlib import Path
import re
import resource
import subprocess
import sys
import tempfile

from test_manual_action import extract_function

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build/host"
ACCESS = "components/access_manager/access_manager.c"
MQTT = "components/mqtt_manager/mqtt_manager.c"

SHIM = r'''
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "access_history.h"
#include "access_runtime_policy.h"
#include "mqtt_publish_gate.h"
#include "mqtt_manager.h"
#include "skac_executor.h"
static bool access_expand_body(const char *input,char *out,size_t capacity,
                               skac_event_id_t event,uint32_t action_id)
{
    (void)event;(void)action_id;
    if(!input||!out||!capacity)return false;
    const size_t length=strlen(input);
    if(length>=capacity)return false;
    memcpy(out,input,length+1u);
    return true;
}

#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(ms) (ms)
#define MQTT_START_RETRY_MS 10000u
#define SKAC_DIAG_MQTT_DROPPED 9
typedef pthread_mutex_t *SemaphoreHandle_t;
static pthread_mutex_t local, edits, broker, schedule = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t available = PTHREAD_COND_INITIALIZER;
static _Thread_local bool in_worker;
static bool early, permit_receive, enqueued, dequeued, reached_reporting;
static bool wifi_online = true;
static unsigned edit_busy, drops_logged, sdk_calls, history_calls;
static bool queue_owned_local, queue_owned_edits;
static uint64_t worker_ms;
static publication_t pending;
static _Thread_local bool owns_local, owns_edits, owns_broker;
typedef publication_t *QueueHandle_t;

static struct {
    SemaphoreHandle_t mutex, edits;
    access_settings_t settings;
    skac_executor_t executor;
    QueueHandle_t publications;
    uint64_t dispatch_seen_ms, boot, sequence;
    uint32_t ingress_revision, mqtt_queued, mqtt_submitted, mqtt_dropped;
    skac_event_id_t mqtt_last_event;
    uint8_t mqtt_last_outcome;
    bool ready, updating, storage_error;
} app;

static int xSemaphoreTake(SemaphoreHandle_t mutex, uint32_t ticks)
{
    if (in_worker && mutex == &local) {
        assert(!pthread_mutex_lock(&schedule));
        reached_reporting = true;
        assert(!pthread_cond_broadcast(&available));
        assert(!pthread_mutex_unlock(&schedule));
    }
    const int result = ticks ? pthread_mutex_lock(mutex) : pthread_mutex_trylock(mutex);
    assert(result == 0 || (result == EBUSY && ticks == 0));
    if (result == 0) {
        if (mutex == &local) { assert(!owns_local); owns_local = true; }
        if (mutex == &edits) { assert(!owns_edits); owns_edits = true; }
        if (mutex == &broker) { assert(!owns_broker); owns_broker = true; }
        if (in_worker && mutex == &local) assert(owns_local);
    }
    if (result == EBUSY && in_worker && mutex == &edits) ++edit_busy;
    return result == 0 ? pdTRUE : 0;
}
static void xSemaphoreGive(SemaphoreHandle_t mutex)
{
    if (mutex == &local) { assert(owns_local); owns_local = false; }
    if (mutex == &edits) { assert(owns_edits); owns_edits = false; }
    if (mutex == &broker) { assert(owns_broker); owns_broker = false; }
    assert(!pthread_mutex_unlock(mutex));
}

static int xQueueSend(QueueHandle_t queue, const void *value, unsigned wait)
{
    assert(owns_local);
    queue_owned_local=owns_local; queue_owned_edits=owns_edits;
    assert(queue == &pending && !wait && !pthread_mutex_lock(&schedule));
    assert(!enqueued);
    *queue = *(const publication_t *)value;
    enqueued = true;
    assert(!pthread_cond_broadcast(&available));
    // Keep the manual handler in its real queue call until the actual worker
    // has tried to publish and reached its counter update under app.mutex.
    while (early && !reached_reporting) assert(!pthread_cond_wait(&available, &schedule));
    assert(!pthread_mutex_unlock(&schedule));
    return pdTRUE;
}
static int xQueueReceive(QueueHandle_t queue, void *value, unsigned wait)
{
    assert(wait == 250 && !pthread_mutex_lock(&schedule));
    if (dequeued) {
        assert(!pthread_mutex_unlock(&schedule));
        pthread_exit(NULL);
    }
    while (!permit_receive || !enqueued) assert(!pthread_cond_wait(&available, &schedule));
    *(publication_t *)value = *queue;
    dequeued = true;
    assert(!pthread_mutex_unlock(&schedule));
    return pdTRUE;
}
static uint64_t now_ms(void) { return in_worker ? worker_ms : 1000; }
static bool wifi_get_sta_ip(char *ip, size_t size) { (void)ip; (void)size; return wifi_online; }
void mqtt_set_network_available(bool available) { assert(available); }
void mqtt_retry_failed_start(void) { abort(); }
static mqtt_status_t s_status = MQTT_STATUS_UP;
static SemaphoreHandle_t s_op_mutex = &broker;
static int client_token;
static void *s_client = &client_token;
static bool ensure_runtime_state(void) { return true; }
mqtt_status_t mqtt_get_status(void) { return s_status; }
static int esp_mqtt_client_publish(void *client, const char *topic, const char *payload,
                                  int length, int qos, int retain)
{
    assert(client == s_client && !length && !qos && !retain);
    assert(in_worker && owns_edits && !owns_local);
    assert(!strcmp(topic, "fixture/topic") && !strcmp(payload, "fixture-payload"));
    ++sdk_calls;
    return 17;
}
static void skac_console_emit(unsigned code, uint64_t now)
{ assert(code == SKAC_DIAG_MQTT_DROPPED && now == worker_ms); ++drops_logged; }
static access_history_record_t record;
static bool access_history_record(const access_history_record_t *value)
{ record=*value; ++history_calls; return true; }
static void history_action_append(char *out, size_t cap, size_t *used, const skac_action_t *action)
{ (void)out; (void)cap; (void)used; (void)action; }
'''

HARNESS = r'''
static void *run_worker(void *unused)
{
    (void)unused;
    in_worker = true;
    mqtt_worker(&pending);
    return NULL;
}
static void init_mutex(pthread_mutex_t *mutex)
{
    pthread_mutexattr_t attr;
    assert(!pthread_mutexattr_init(&attr));
    assert(!pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK));
    assert(!pthread_mutex_init(mutex, &attr));
    assert(!pthread_mutexattr_destroy(&attr));
}
typedef enum {
    SCENARIO_NORMAL,
    SCENARIO_REVOCATION,
    SCENARIO_DELETE_REORDER,
    SCENARIO_EXPIRED,
    SCENARIO_DISCONNECTED,
    SCENARIO_OPERATION_BUSY,
    SCENARIO_KEYPAD,
} scenario_mode_t;
static void scenario(const char *label, bool manual, bool before_release,
                     scenario_mode_t mode, bool expect_submitted)
{
    init_mutex(&local); init_mutex(&edits); init_mutex(&broker);
    memset(&app,0,sizeof(app));
    app.mutex=&local;app.edits=&edits;app.publications=&pending;
    app.ready=true;app.boot=1;app.settings.revision=app.ingress_revision=7;
    app.settings.hardware.generation=3;
    app.settings.core.policy.action_count=1;
    const skac_action_t action={.id=6,.kind=SKAC_ACTION_MQTT,.mqtt_reference=1};
    app.settings.core.policy.actions[0]=action;
    strcpy(app.settings.actions[0].topic,"fixture/topic");
    strcpy(app.settings.actions[0].payload,"fixture-payload");
    if (mode==SCENARIO_DELETE_REORDER) {
        app.settings.core.policy.action_count=2;
        app.settings.core.policy.actions[1]=(skac_action_t){.id=99,.kind=SKAC_ACTION_MQTT,.mqtt_reference=2};
        strcpy(app.settings.actions[1].topic,"other/topic");
        strcpy(app.settings.actions[1].payload,"other-payload");
    }
    app.executor=(skac_executor_t){.boot_id=app.boot,.policy_revision=7,.configured=true,.armed=true,
        .config=app.settings.hardware,.providers={.enqueue_mqtt=enqueue_mqtt}};
    early=before_release; permit_receive=before_release; wifi_online=true; s_status=MQTT_STATUS_UP;
    enqueued=dequeued=reached_reporting=false;
    edit_busy=drops_logged=sdk_calls=history_calls=0; memset(&record,0,sizeof(record));
    queue_owned_local=queue_owned_edits=false;
    worker_ms=mode==SCENARIO_EXPIRED?3001:1000;
    if(mode==SCENARIO_OPERATION_BUSY)assert(!pthread_mutex_lock(&broker));
    pthread_t thread;
    assert(!pthread_create(&thread,NULL,run_worker,NULL));
    if(manual){
        cJSON *request=cJSON_Parse("{\"id\":6,\"revision\":7,\"confirm\":true}");
        cJSON *reply=NULL;const char *error=NULL;
        assert(access_manager_test_action(request,&reply,&error)==ESP_OK && reply);
        assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(reply,"success")));
        assert(cJSON_GetObjectItemCaseSensitive(reply,"outcome")->valueint==SKAC_ACTION_MQTT_QUEUED);
        assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(reply,"history_recorded")));
        assert(record.manual_test && record.action_outcomes[0]==SKAC_ACTION_MQTT_QUEUED);
        cJSON_Delete(reply);cJSON_Delete(request);
    }else{
        // Established keypad dispatch holds the local mutex and supplies an
        // admitted plan without the edit gate. Use the same executor/queue.
        assert(xSemaphoreTake(app.mutex,portMAX_DELAY)==pdTRUE);
        skac_action_plan_t plan={.event_id={1,1},.decision=SKAC_DECISION_ALLOW,.count=1,
            .policy_revision=7,.hardware_generation=3,.actions={{.rule_id=42,.action=action}}};
        skac_execution_report_t report={0};
        app.dispatch_seen_ms=1000;
        assert(skac_executor_submit(&app.executor,&plan,1000,&report)==SKAC_OK);
        assert(report.outcomes[0]==SKAC_ACTION_MQTT_QUEUED);
        xSemaphoreGive(app.mutex);
    }
    assert(!pthread_mutex_lock(&schedule));
    if(mode==SCENARIO_REVOCATION || mode==SCENARIO_DELETE_REORDER) {
        // Model the actual edit commit lock order: edits excludes configuration
        // activation, and local protects the live settings/executor. The old
        // queued one-based location now resolves to a different valid MQTT action.
        assert(xSemaphoreTake(app.edits,portMAX_DELAY)==pdTRUE);
        assert(xSemaphoreTake(app.mutex,portMAX_DELAY)==pdTRUE);
        if (mode==SCENARIO_DELETE_REORDER) {
            app.settings.core.policy.action_count=1;
            app.settings.core.policy.actions[0]=(skac_action_t){.id=99,.kind=SKAC_ACTION_MQTT,.mqtt_reference=1};
            strcpy(app.settings.actions[0].topic,"other/topic");
            strcpy(app.settings.actions[0].payload,"other-payload");
        }
        app.settings.revision=app.ingress_revision=8;
        xSemaphoreGive(app.mutex); xSemaphoreGive(app.edits);
    }
    if (mode==SCENARIO_DISCONNECTED) s_status=MQTT_STATUS_ERROR;
    permit_receive=true;
    assert(!pthread_cond_broadcast(&available));
    assert(!pthread_mutex_unlock(&schedule));
    assert(!pthread_join(thread,NULL));
    if(mode==SCENARIO_OPERATION_BUSY)assert(!pthread_mutex_unlock(&broker));
    if (app.mqtt_submitted!=(unsigned)expect_submitted)
        fprintf(stderr,"FAIL %s: expected submitted=%u, got %u (queued=%u dropped=%u)\n",
                label,(unsigned)expect_submitted,app.mqtt_submitted,app.mqtt_queued,app.mqtt_dropped);
    assert(app.mqtt_queued==1 && app.mqtt_submitted==(unsigned)expect_submitted &&
           app.mqtt_dropped==(unsigned)!expect_submitted);
    assert(sdk_calls==(unsigned)expect_submitted && drops_logged==(unsigned)!expect_submitted);
    assert(edit_busy==0);
    if (manual) {
        assert(queue_owned_local);
        if (before_release) assert(!queue_owned_edits);
        assert(history_calls==1 && record.manual_test && record.boot_id==app.boot &&
               record.sequence==1 && record.action_ids_known && record.action_ids[0]==6 &&
               record.decision==SKAC_DECISION_ALLOW &&
               record.action_outcomes[0]==SKAC_ACTION_MQTT_QUEUED && !record.failed);
    } else assert(history_calls==0);
    printf("%s: queued=%u submitted=%u dropped=%u edit_busy=%u SDK calls=%u\n",
           label,app.mqtt_queued,app.mqtt_submitted,app.mqtt_dropped,edit_busy,sdk_calls);
}
int main(void)
{
    scenario("manual / early forced schedule",true,true,SCENARIO_NORMAL,true);
    scenario("manual / worker after handler",true,false,SCENARIO_NORMAL,true);
    scenario("keypad / worker before local mutex release",false,true,SCENARIO_KEYPAD,true);
    scenario("manual / revision revoked after enqueue",true,false,SCENARIO_REVOCATION,false);
    scenario("manual / action deleted and location reordered",true,false,SCENARIO_DELETE_REORDER,false);
    scenario("manual / stale at dequeue",true,false,SCENARIO_EXPIRED,false);
    scenario("manual / disconnected after enqueue",true,false,SCENARIO_DISCONNECTED,false);
    scenario("manual / broker operation mutex busy",true,false,SCENARIO_OPERATION_BUSY,false);
}
'''


def source(path: str, revision: str) -> str:
    if revision:
        return subprocess.check_output(["git", "show", f"{revision}:{path}"], cwd=ROOT, text=True)
    return (ROOT / path).read_text()


def main() -> None:
    revision = sys.argv[1] if len(sys.argv) > 1 else ""
    access, mqtt = (source(path, revision) for path in (ACCESS, MQTT))
    publication = re.search(r"typedef struct \{[^{}]*\} publication_t;", access)
    assert publication
    functions = [extract_function(access, sig) for sig in (
        "static void count_up(", "static bool enqueue_mqtt(", "static bool mqtt_publication_still_valid(",
        "static bool mqtt_try_edit_lock(", "static int mqtt_publish_under_edit_lock(",
        "static void mqtt_release_edit_lock(", "static int mqtt_publish_if_edits_idle(",
        "static void mqtt_track_network(", "static void mqtt_worker(", "esp_err_t access_manager_test_action(",
    )]
    publish_functions = [extract_function(mqtt, sig) for sig in (
        "static bool mqtt_publish_try_lock(", "static bool mqtt_publish_ready(", "static int mqtt_publish_send(",
        "static void mqtt_publish_unlock(", "int mqtt_publish(",
    )]
    cache = (BUILD / "CMakeCache.txt").read_text()
    json = Path(re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE).group(1)) / "cJSON"
    dirs = [ROOT / f"components/{name}/include" for name in
            ("access_manager", "access_history", "skac_config", "skac_access", "skac_executor", "skac_hardware", "mqtt_manager")]
    with tempfile.TemporaryDirectory(prefix="skac-mqtt-manual-") as tmp:
        program = Path(tmp) / "repro.c"
        binary = program.with_suffix("")
        program.write_text("\n".join(["#define _POSIX_C_SOURCE 200809L",
                                       '#include "access_settings.h"', publication[0], SHIM,
                                       *publish_functions, *functions, HARNESS]))
        libraries = ["skac_executor", "skac_access", "skac_hardware", "skac_config", "skac_json"]
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pthread",
                        "-fsanitize=address,undefined", *[f"-I{p}" for p in [*dirs, json, ROOT / "tests/host/web_shim"]],
                        str(program), *[str(BUILD / f"lib{lib}.a") for lib in libraries], "-lm", "-o", str(binary)],
                       check=True)
        subprocess.run([str(binary)], check=True, timeout=15,
                       preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE, (0, 0)))


if __name__ == "__main__":
    main()
