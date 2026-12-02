# SPDX-License-Identifier: GPL-3.0-only
"""Compile the production HTTP worker against bounded scheduling fakes."""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "components/access_manager/access_manager.c").read_text()


def extract(signature: str) -> str:
    start = SOURCE.index(signature)
    opening = SOURCE.index("{", start)
    depth = 0
    for pos in range(opening, len(SOURCE)):
        if SOURCE[pos] == "{":
            depth += 1
        elif SOURCE[pos] == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:pos + 1]
    raise AssertionError(f"unterminated function: {signature}")


PRELUDE = r"""
#include <assert.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "access_settings.h"
#include "access_expand.h"
#include "access_runtime_policy.h"
#define portMAX_DELAY UINT32_MAX
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(ms) (ms)
typedef void *SemaphoreHandle_t;
typedef struct queue *QueueHandle_t;
typedef int BaseType_t;
typedef struct { bool fault, armed; } executor_state_t;
typedef struct {
 access_settings_t settings;
 executor_state_t executor;
 bool updating, storage_error;
 bool http_enabled;
 uint32_t ingress_revision;
 uint32_t dispatch_seen_ms;
 uint32_t http_queued;
 uint32_t http_submitted, http_responses, http_failed, http_dropped;
 skac_event_id_t http_last_event;
 uint32_t http_last_action;
 int http_last_status;
 uint8_t http_last_outcome;
 QueueHandle_t http_requests;
 SemaphoreHandle_t mutex, edits;
} app_state_t;
typedef struct {
 uint16_t reference;
 uint32_t action_id;
 skac_event_id_t event;
 uint64_t received_ms;
 uint32_t revision, station_session;
} publication_t;
typedef struct queue { publication_t items[4]; size_t count, index; bool full; } queue_t;
static app_state_t app;
static int mutex_token, edits_token;
static queue_t requests, full_queue;
static unsigned held_locks, send_count;
static bool edits_busy, online;
static uint64_t clock_ms;
static uint32_t station_session;
static int send_result = 204;
static jmp_buf worker_end;
static bool queue_deleted, worker_deleted;
static char sent_body[ACCESS_HTTP_STRING_MAX];
static void count_up(uint32_t *value) { if (*value != UINT32_MAX) ++*value; }
static uint64_t now_ms(void) { return clock_ms; }
static uint32_t wifi_station_session(void) { return online ? station_session : 0; }
static int xSemaphoreTake(SemaphoreHandle_t sem, uint32_t wait) {
 (void)wait;
 if (sem == &edits_token && edits_busy) return pdFALSE;
 ++held_locks; return pdTRUE;
}
static void xSemaphoreGive(SemaphoreHandle_t sem) { (void)sem; assert(held_locks); --held_locks; }
static unsigned uxQueueMessagesWaiting(QueueHandle_t queue) { return (unsigned)(queue->count-queue->index); }
static void vQueueDelete(QueueHandle_t queue) { (void)queue; queue_deleted=true; }
static void vTaskDelete(void *task) { (void)task; worker_deleted=true; longjmp(worker_end,2); }
static BaseType_t xQueueReceive(QueueHandle_t handle, publication_t *out, uint32_t wait) {
 (void)wait; queue_t *queue=handle;
 if (queue->index == queue->count) longjmp(worker_end, 1);
 *out=queue->items[queue->index++]; return pdTRUE;
}
static BaseType_t xQueueSend(QueueHandle_t handle, const publication_t *item, uint32_t wait) {
 (void)wait; queue_t *queue=handle;
 if (queue->full || queue->count==4) return pdFALSE;
 queue->items[queue->count++]=*item; return pdTRUE;
}
bool access_expand_body(const char *in, char *out, size_t cap,
                               skac_event_id_t event, uint32_t action) {
 (void)event; (void)action; size_t len=strlen(in);
 if (len>=cap) return false;
 memcpy(out,in,len+1);
 return true;
}
void access_http_unpack(const access_action_info_t *info,
                               const char **url,const char **headers,const char **body) {
 (void)info; *url="http://127.0.0.1/test"; *headers="Content-Type: text/plain"; *body="event";
}
const char *access_http_method(const access_action_info_t *info) { (void)info; return "POST"; }
static int access_http_send(const char *url,const char *method,const char *headers,
                            const char *body,unsigned timeout) {
 assert(held_locks==0); assert(!strcmp(url,"http://127.0.0.1/test"));
 assert(!strcmp(method,"POST") && !strcmp(headers,"Content-Type: text/plain"));
 assert(timeout==1000); snprintf(sent_body,sizeof(sent_body),"%s",body); ++send_count;
 /* A configuration edit can acquire both gates during network I/O. */
 assert(xSemaphoreTake(&edits_token,0)==pdTRUE); ++app.ingress_revision;
 xSemaphoreGive(&edits_token); return send_result;
}
"""

TEST = r"""
static void run_worker(publication_t *items,size_t count) {
 memset(&requests,0,sizeof(requests));
 if(count) memcpy(requests.items,items,count*sizeof(*items));
 requests.count=count; app.http_requests=&requests;
 if (!setjmp(worker_end)) http_worker(&requests);
}
int main(void) {
 app.mutex=&mutex_token; app.edits=&edits_token; app.executor.armed=true; app.http_enabled=true;
 app.ingress_revision=7; station_session=3; online=true;
 skac_action_t *action=&app.settings.core.policy.actions[0];
 action->id=42; action->kind=SKAC_ACTION_HTTP; action->http_reference=1;
 app.settings.core.policy.action_count=1; app.settings.revision=7;
 app.settings.actions[0].http.method=2; app.settings.actions[0].http.timeout_ms=1000;
 publication_t batch[4]={
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=1},.received_ms=1000,.revision=6,.station_session=3},
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=2},.received_ms=1000,.revision=7,.station_session=2},
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=3},.received_ms=0,.revision=7,.station_session=3},
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=4},.received_ms=1000,.revision=7,.station_session=3}};
 clock_ms=1100; run_worker(batch,4);
 assert(send_count==1 && app.http_submitted==1 && app.http_responses==1 && app.http_dropped==3);
 assert(!strcmp(sent_body,"event") && held_locks==0);
 /* Expired and offline work is dropped without replay. */
 publication_t aged={.reference=1,.action_id=42,.event={.boot=9,.sequence=5},
  .received_ms=2000,.revision=7,.station_session=3};
 clock_ms=4001; online=false; run_worker(&aged,1);
 assert(send_count==1 && app.http_dropped==4);
 /* Queue saturation drops admission before any HTTP call. */
 memset(&full_queue,0,sizeof(full_queue)); full_queue.full=true;
 app.http_requests=&full_queue; app.dispatch_seen_ms=(uint32_t)clock_ms; online=true;
 station_session=3; app.ingress_revision=7;
 assert(!enqueue_http(NULL,1,(skac_event_id_t){.boot=9,.sequence=6},7));
 assert(app.http_dropped==5 && send_count==1 && held_locks==0);
 /* A deleted or disabled action cannot reuse an old queue entry, even
    if the table position now refers to another configured action. */
 online=true; app.ingress_revision=app.settings.revision=7; clock_ms=2001;
 action->id=43; run_worker(&aged,1);
 action->id=42; action->disabled=true; run_worker(&aged,1);
 assert(send_count==1 && app.http_dropped==7);
 /* Disabling the last HTTP action lets the idle worker release its queue and exit. */
 app.http_enabled=false; memset(&requests,0,sizeof(requests)); app.http_requests=&requests;
 run_worker(NULL,0);
 assert(worker_deleted&&queue_deleted&&app.http_requests==NULL&&held_locks==0);
 puts("PASS HTTP worker valid/revoked/expired/offline/session-change/full-queue and unlocked-I/O cases");
 return 0;
}
"""


def main() -> None:
    c_source = "\n".join((
        PRELUDE,
        extract("static bool enqueue_http(void *context, uint16_t reference, skac_event_id_t event,"),
        extract("static void http_worker(void *arg)"),
        TEST,
    ))
    with tempfile.TemporaryDirectory(prefix="skac-http-worker-") as temp:
        source = Path(temp) / "http_worker.c"
        binary = Path(temp) / "http_worker"
        source.write_text(c_source)
        includes = [
            ROOT / "components/access_manager/include",
            ROOT / "components/skac_access/include",
            ROOT / "components/skac_config/include",
            ROOT / "components/skac_executor/include",
        ]
        json_include = Path(sys.argv[1]) / "cJSON"
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                   "-Wshadow", "-Wpedantic"]
        command.extend(("-I", str(json_include)))
        for include in includes:
            command.extend(("-I", str(include)))
        command.extend((str(source), "-o", str(binary)))
        subprocess.run(command, check=True)
        subprocess.run((str(binary),), check=True)


if __name__ == "__main__":
    main()
