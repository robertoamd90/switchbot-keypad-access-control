# SPDX-License-Identifier: GPL-3.0-only
"""Compile the production HTTP worker, its lifecycle and restore hooks against
bounded scheduling fakes, the real executor/access planner and real request
packing/expansion. No network: the transport is a synthetic status source."""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "components/access_manager/access_manager.c").read_text()


def extract(signature: str, definition: bool = False) -> str:
    # Forward declarations share the signature; definitions are the last match.
    start = SOURCE.rindex(signature) if definition else SOURCE.index(signature)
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
#include <stdlib.h>
#include <string.h>
#include "access_settings.h"
#include "access_expand.h"
#include "access_runtime_policy.h"
#include "skac_executor.h"
#include "skac_event_internal.h"
#define portMAX_DELAY UINT32_MAX
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
#define HTTP_QUEUE_MAX 8
#define HTTP_WORKER_STACK_BYTES 6144
#define ESP_LOGW(tag, ...) ((void)(tag), ++worker_warnings)
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
typedef void *SemaphoreHandle_t;
typedef struct queue *QueueHandle_t;
typedef int BaseType_t;
typedef struct {
 uint64_t seen_ms;
 int64_t wall_time_ms;
 uint64_t keypad;
 uint32_t generation, credential_id;
 uint8_t method, decision;
 bool wall_time_available, manual_test;
 uint8_t profile;
 bool default_access;
} dispatch_context_t;
typedef struct {
 uint64_t id;
 uint32_t generation;
 char name[ACCESS_KEYPAD_NAME_SIZE];
} keypad_name_t;
typedef struct {
 access_settings_t settings;
 skac_executor_t executor;
 bool updating, storage_error;
 bool http_enabled;
 uint32_t ingress_revision;
 dispatch_context_t dispatch;
 keypad_name_t keypad_names[SKAC_MAX_KEYPADS];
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
 int64_t wall_time_ms;
 uint64_t keypad;
 uint32_t generation;
 uint32_t credential_id;
 uint32_t revision, station_session;
 uint8_t method, decision;
 bool wall_time_available;
 bool manual_test;
 uint8_t profile;
 bool default_access;
} publication_t;
typedef struct queue { publication_t items[8]; size_t count, index; bool full; } queue_t;
static app_state_t app;
static int mutex_token, edits_token;
static queue_t requests, full_queue, created_queue;
static unsigned held_locks, send_count, edit_attempts, worker_warnings;
static unsigned queue_creates, task_creates;
static bool edits_busy, online, fail_queue_create, fail_task_create;
static uint64_t clock_ms;
static uint32_t station_session;
static int send_result = 204;
static jmp_buf worker_end;
static bool queue_deleted, worker_deleted;
static char sent_headers[ACCESS_HTTP_HEADERS_MAX + 1u];
static char sent_body[ACCESS_HTTP_BODY_MAX + 1u];
static const char *expected_headers = "Content-Type: text/plain";
static unsigned allocation_count, fail_allocation_number;
static bool remove_on_allocate, remove_on_submit;
static void remove_request(void) {
 assert(held_locks==0);
 access_http_release(&app.settings.actions[0]);
 app.settings.core.policy.action_count=0;
 app.ingress_revision=++app.settings.revision;
}
static void *test_malloc(size_t size) {
 ++allocation_count;
 if(remove_on_allocate){remove_on_allocate=false;remove_request();}
 if (allocation_count==fail_allocation_number) return NULL;
 return malloc(size);
}
#define malloc test_malloc
static void count_up(uint32_t *value) { if (*value != UINT32_MAX) ++*value; }
static uint64_t now_ms(void) { return clock_ms; }
static uint32_t wifi_station_session(void) { return online ? station_session : 0; }
static int xSemaphoreTake(SemaphoreHandle_t sem, uint32_t wait) {
 (void)wait;
 if (sem == &edits_token) { ++edit_attempts; if (edits_busy) return pdFALSE; }
 ++held_locks; return pdTRUE;
}
static void xSemaphoreGive(SemaphoreHandle_t sem) { (void)sem; assert(held_locks); --held_locks; }
static unsigned uxQueueMessagesWaiting(QueueHandle_t queue) { return (unsigned)(queue->count-queue->index); }
static void vQueueDelete(QueueHandle_t queue) { (void)queue; queue_deleted=true; }
static void skac_resources_task_exit(void) {}
static void vTaskDelete(void *task) { (void)task; worker_deleted=true; longjmp(worker_end,2); }
static BaseType_t xQueueReceive(QueueHandle_t handle, publication_t *out, uint32_t wait) {
 (void)wait; queue_t *queue=handle;
 if (queue->index == queue->count) longjmp(worker_end, 1);
 *out=queue->items[queue->index++]; return pdTRUE;
}
static BaseType_t xQueueSend(QueueHandle_t handle, const publication_t *item, uint32_t wait) {
 (void)wait; queue_t *queue=handle;
 if (queue->full || queue->count==8) return pdFALSE;
 queue->items[queue->count++]=*item; return pdTRUE;
}
static QueueHandle_t xQueueCreate(unsigned length, size_t size) {
 assert(length==HTTP_QUEUE_MAX && size==sizeof(publication_t)); ++queue_creates;
 if (fail_queue_create) return NULL;
 memset(&created_queue,0,sizeof(created_queue)); return &created_queue;
}
static void http_worker(void *arg);
static BaseType_t xTaskCreate(void (*fn)(void *), const char *name, unsigned stack,
                              void *arg, unsigned priority, void *handle) {
 assert(fn==http_worker && !strcmp(name,"http-actions") && stack==HTTP_WORKER_STACK_BYTES &&
        arg==&created_queue && priority==3 && !handle);
 ++task_creates; return fail_task_create ? pdFALSE : pdPASS;
}
/* Synthetic TLS gate: a successful wait advances the clock by tls_wait_ms and
   may model a configuration commit landing during the wait. */
static bool tls_held, tls_timeout, tls_commit_during_wait;
static unsigned tls_acquires, tls_last_wait;
static uint64_t tls_wait_ms, send_started_ms;
static bool access_tls_acquire(unsigned wait_ms) {
 assert(!tls_held && held_locks==0); ++tls_acquires; tls_last_wait=wait_ms;
 if (tls_timeout) { clock_ms+=wait_ms; return false; }
 assert(tls_wait_ms<=wait_ms); clock_ms+=tls_wait_ms;
 if (tls_commit_during_wait) ++app.ingress_revision;
 tls_held=true; return true;
}
static void access_tls_release(void) { assert(tls_held && held_locks==0); tls_held=false; }
static int access_http_send(const char *url,const char *method,const char *headers,
                            const char *body,unsigned timeout) {
 if(remove_on_submit){remove_on_submit=false;remove_request();}
 assert(held_locks==0);
 /* HTTPS is sent only while the worker holds the TLS gate; plain HTTP never takes it. */
 if(!strcmp(url,"https://127.0.0.1/test")) assert(tls_held); else { assert(!strcmp(url,"http://127.0.0.1/test")); assert(!tls_held); }
 send_started_ms=clock_ms;
 assert(!strcmp(method,"POST"));
 if(expected_headers) assert(!strcmp(headers,expected_headers));
 assert(timeout==1000);
 snprintf(sent_headers,sizeof(sent_headers),"%s",headers);
 snprintf(sent_body,sizeof(sent_body),"%s",body); ++send_count;
 /* No lock is held during I/O, so a configuration commit can land here. */
 ++app.ingress_revision; return send_result;
}
"""

TEST = r"""
static void run_worker(publication_t *items,size_t count) {
 memset(&requests,0,sizeof(requests));
 if(count) memcpy(requests.items,items,count*sizeof(*items));
 requests.count=count; app.http_requests=&requests;
 if (!setjmp(worker_end)) http_worker(&requests);
}
static void run_queue(queue_t *queue) {
 if (!setjmp(worker_end)) http_worker(queue);
}
static void pack(size_t index, const char *body) {
 access_http_release(&app.settings.actions[index]);
 assert(access_http_pack(&app.settings.actions[index],ACCESS_HTTP_POST,1000,
        "http://127.0.0.1/test","Content-Type: text/plain",body));
}
static void pack_long_headers(size_t index, const char *headers) {
 access_http_release(&app.settings.actions[index]);
 assert(access_http_pack(&app.settings.actions[index],ACCESS_HTTP_POST,1000,
        "http://127.0.0.1/test",headers,"payload"));
}
static void pack_url(size_t index, const char *url) {
 access_http_release(&app.settings.actions[index]);
 assert(access_http_pack(&app.settings.actions[index],ACCESS_HTTP_POST,1000,
        url,"Content-Type: text/plain","event ${event_id}"));
}
static publication_t fresh(uint64_t sequence) {
 app.ingress_revision=app.settings.revision=7; online=true; station_session=3;
 return (publication_t){.reference=1,.action_id=42,.event={.boot=9,.sequence=sequence},
  .received_ms=clock_ms,.revision=7,.station_session=3};
}
static bool no_output(void *context,uint8_t index,bool active){(void)context;(void)index;(void)active;return true;}
static unsigned mqtt_enqueued;
static bool fake_mqtt(void *context,uint16_t reference,skac_event_id_t event,uint64_t revision)
{(void)context;(void)event;assert(reference==2&&revision==7);++mqtt_enqueued;return true;}

static void check_queue_admission_and_expiry(void) {
 publication_t batch[4]={
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=1},.received_ms=1000,.revision=6,.station_session=3},
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=2},.received_ms=1000,.revision=7,.station_session=2},
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=3},.received_ms=0,.revision=7,.station_session=3},
  {.reference=1,.action_id=42,.event={.boot=9,.sequence=4},.received_ms=1000,.revision=7,.station_session=3}};
 clock_ms=1100; run_worker(batch,4);
 assert(send_count==1 && app.http_submitted==1 && app.http_responses==1 && app.http_dropped==3);
 /* Entry 3 is sent; the commit simulated during its I/O makes entry 4 stale. */
 assert(!strcmp(sent_body,"event 0000000000000009-3") && held_locks==0);
 /* Expired and offline work is dropped without replay. */
 publication_t aged={.reference=1,.action_id=42,.event={.boot=9,.sequence=5},
  .received_ms=2000,.revision=7,.station_session=3};
 clock_ms=4001; online=false; run_worker(&aged,1);
 assert(send_count==1 && app.http_dropped==4);
 /* Queue saturation drops admission before any HTTP call. */
 memset(&full_queue,0,sizeof(full_queue)); full_queue.full=true;
 app.http_requests=&full_queue; app.dispatch=(dispatch_context_t){.seen_ms=clock_ms}; online=true;
 station_session=3; app.ingress_revision=7;
 assert(!enqueue_http(NULL,1,(skac_event_id_t){.boot=9,.sequence=6},7));
 assert(app.http_dropped==5 && send_count==1 && held_locks==0);
 /* A deleted or disabled action cannot reuse an old queue entry, even
    if the table position now refers to another configured action. */
 skac_action_t *action=&app.settings.core.policy.actions[0];
 online=true; app.ingress_revision=app.settings.revision=7; clock_ms=2001;
 action->id=43; run_worker(&aged,1);
 action->id=42; action->disabled=true; run_worker(&aged,1);
 action->disabled=false;
 assert(send_count==1 && app.http_dropped==7);
}
static void check_mqtt_edit_gate_does_not_drop_http(void) {
 /* The MQTT worker holds app.edits across a synchronous publish. A fresh,
    committed HTTP request must still be delivered meanwhile. */
 clock_ms=10000; publication_t request=fresh(10);
 const unsigned sends=send_count, attempts=edit_attempts; const uint32_t dropped=app.http_dropped;
 edits_busy=true; run_worker(&request,1); edits_busy=false;
 assert(send_count==sends+1 && app.http_dropped==dropped && !strcmp(sent_body,"event 0000000000000009-10"));
 assert(edit_attempts==attempts && held_locks==0 && app.http_last_outcome==3);
}
static void check_response_accounting(void) {
 /* Non-2xx responses and transport failures are failed, never retried. */
 clock_ms=11000; publication_t request=fresh(11);
 const uint32_t failed=app.http_failed, responses=app.http_responses, submitted=app.http_submitted;
 send_result=503; run_worker(&request,1);
 assert(app.http_failed==failed+1 && app.http_responses==responses && app.http_submitted==submitted+1);
 assert(app.http_last_status==503 && app.http_last_outcome==4 && app.http_last_event.sequence==11);
 request=fresh(12); send_result=-1; run_worker(&request,1);
 assert(app.http_failed==failed+2 && app.http_responses==responses && app.http_submitted==submitted+2);
 assert(app.http_last_status==-1 && app.http_last_outcome==4 && app.http_last_event.sequence==12);
 request=fresh(13); send_result=302; run_worker(&request,1);
 assert(app.http_failed==failed+3 && app.http_last_status==302 && app.http_last_outcome==4);
 send_result=204;
}
static void check_expand_failure_drops_without_send(void) {
 /* Profiles saved before consolidation can hold removed or unknown templates. */
 clock_ms=12000; pack(0,"old=${action_id}");
 publication_t request=fresh(14);
 const unsigned sends=send_count; const uint32_t dropped=app.http_dropped, submitted=app.http_submitted;
 run_worker(&request,1);
 assert(send_count==sends && app.http_dropped==dropped+1 && app.http_submitted==submitted);
 assert(app.http_last_outcome==5 && held_locks==0);
 assert(!access_action_template_valid(&app.settings.core.policy.actions[0],&app.settings.actions[0]));
 pack(0,"event ${event_id}");
}
static void check_maximum_request_and_allocation_failure(void) {
 char maximum[ACCESS_HTTP_BODY_MAX+1u];
 memset(maximum,'x',sizeof(maximum)-1u); maximum[sizeof(maximum)-1u]='\0';
 clock_ms=13000; pack(0,maximum); publication_t request=fresh(15);
 unsigned sends=send_count; run_worker(&request,1);
 assert(send_count==sends+1u && strlen(sent_body)==ACCESS_HTTP_BODY_MAX);
 request=fresh(16); sends=send_count; uint32_t dropped=app.http_dropped;
 allocation_count=0; fail_allocation_number=1; run_worker(&request,1);
 assert(send_count==sends && app.http_dropped==dropped+1u && held_locks==0);
 char long_headers[600]="X: "; memset(long_headers+3,'h',sizeof(long_headers)-4u); long_headers[sizeof(long_headers)-1u]='\0';
 pack_long_headers(0,long_headers);
 request=fresh(17); dropped=app.http_dropped; allocation_count=0; fail_allocation_number=1;
 run_worker(&request,1);
 assert(send_count==sends && app.http_dropped==dropped+1u && held_locks==0);
 request=fresh(18); dropped=app.http_dropped; allocation_count=0; fail_allocation_number=2;
 run_worker(&request,1);
 assert(send_count==sends && app.http_dropped==dropped+1u && held_locks==0);
 fail_allocation_number=0;
 pack(0,"event ${event_id}");
}
static void check_request_released_during_edit(void) {
 char body[ACCESS_HTTP_BODY_MAX+1u];memset(body,'x',sizeof(body)-1u);body[sizeof(body)-1u]=0;
 for(unsigned phase=0;phase<2;phase++){
  app.settings.core.policy.action_count=1;pack(0,body);
  assert(app.settings.actions[0].http.is_external);
  publication_t requests_to_send[]={fresh(19),fresh(20)};
  const unsigned sent=send_count;const uint32_t dropped=app.http_dropped;
  remove_on_allocate=phase==0;remove_on_submit=phase==1;
  run_worker(requests_to_send,2);
  assert(!app.settings.core.policy.action_count&&send_count==sent+phase);
  assert(app.http_dropped==dropped+2u-phase);
  if(phase==1)assert(!strcmp(sent_body,body));
 }
 app.settings.core.policy.action_count=1;
 pack(0,"event ${event_id}");
}
static void check_credential_triggered_http(void) {
 /* Real planner and executor: one credential grants MQTT then HTTP. */
 access_settings_t *s=&app.settings;
 assert(skac_access_init(&s->core,9,UINT64_C(0xc00000000001),1)==SKAC_OK);
 skac_access_policy_t policy={0};
 policy.hardware_generation=5; policy.credential_count=2;
 policy.credentials[1]=(skac_credential_t){.id=12,.key={.keypad=UINT64_C(0xc00000000001),
  .pairing_generation=1,.method=SKAC_METHOD_NONE},.enabled=true,.label="Main Lock"};
 policy.credentials[0]=(skac_credential_t){.id=11,.key={.keypad=UINT64_C(0xc00000000001),
  .pairing_generation=1,.method=SKAC_METHOD_FINGERPRINT,.device_reference=3},.enabled=true,.label="Owner \"A\" \\"};
 policy.action_count=2;
 policy.actions[0]=(skac_action_t){.id=42,.kind=SKAC_ACTION_HTTP,.http_reference=1,.escape_mode=SKAC_ESCAPE_JSON};
 policy.actions[1]=(skac_action_t){.id=50,.kind=SKAC_ACTION_MQTT,.mqtt_reference=2};
 policy.credentials[0].profile=1;
 policy.profiles[0]=(skac_profile_t){.name="Staff \"B\"",.action_count=2,.action_ids={50,42}};
 assert(skac_access_apply(&s->core,&policy,0)==SKAC_OK);
 s->core.revision=7;
 app.keypad_names[0]=(keypad_name_t){.id=UINT64_C(0xc00000000001),.generation=1,.name="Front \"Door\""};
 access_http_release(&s->actions[0]);
 assert(access_http_pack(&s->actions[0],ACCESS_HTTP_POST,1000,"http://127.0.0.1/test",
        "Authorization: Bearer tok${notavar}\nX-Cred: ${credential}\nX-Pad: ${keypad}\nX-Method: ${method}\nX-Time: ${timestamp}\nX-Profile: ${profile}",
        "{\"id\":\"${event_id}\",\"p\":\"${profile}\",\"c\":\"${credential}\",\"k\":\"${keypad}\",\"m\":\"${method}\",\"t\":\"${timestamp}\"}"));
 skac_config_t config; skac_config_defaults(SKAC_TARGET_ESP32,&config); config.generation=5;
 const skac_hardware_policy_t hardware={.target=SKAC_TARGET_ESP32,.valid_gpio_mask=UINT64_MAX,
  .output_gpio_mask=UINT64_MAX,.module_confirmed=true};
 skac_action_providers_t providers={.write_output=no_output,.enqueue_http=enqueue_http};
 providers.enqueue_mqtt=fake_mqtt;
 assert(skac_executor_init(&app.executor,9)==SKAC_OK);
 assert(skac_executor_configure(&app.executor,&config,&hardware,7,&providers)==SKAC_OK);
 assert(skac_executor_arm(&app.executor)==SKAC_OK);
 clock_ms=20000; (void)fresh(0);
 queue_t queue={0}; app.http_requests=&queue;
 const skac_verified_event_t event={.data={.id={9,30},.credential={UINT64_C(0xc00000000001),1,
  SKAC_METHOD_FINGERPRINT,3},.kind=SKAC_EVENT_CREDENTIAL,.session_generation=1,.monotonic_ms=clock_ms},
  .assurance=SKAC_INTERNAL_LIMITED_NATIVE};
 skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)}; skac_action_outcome_t report_o[SKAC_PLAN_ACTIONS];skac_execution_report_t report={SKAC_REPORT_BUFFER(report_o)};
 assert(skac_access_evaluate_native(&s->core,&event,&plan)==SKAC_DECISION_ALLOW && plan.count==2);
 app.dispatch=(dispatch_context_t){.seen_ms=clock_ms,.wall_time_ms=INT64_C(1776000000123),
  .wall_time_available=true,.keypad=UINT64_C(0xc00000000001),.generation=1,.credential_id=11,
  .method=3,.manual_test=false,.profile=plan.profile};
 assert(skac_executor_submit(&app.executor,&plan,clock_ms,&report)==SKAC_OK);
 assert(report.outcomes[0]==SKAC_ACTION_MQTT_QUEUED && report.outcomes[1]==SKAC_ACTION_HTTP_QUEUED);
 assert(mqtt_enqueued==1 && queue.count==1 && queue.items[0].action_id==42 &&
        queue.items[0].event.sequence==30 && queue.items[0].revision==7);
 /* MQTT is publishing under app.edits while the HTTP worker runs. */
 expected_headers=NULL;
 const unsigned sends=send_count; edits_busy=true; clock_ms+=100; run_queue(&queue); edits_busy=false;
 assert(send_count==sends+1 && app.http_last_outcome==3);
 assert(!strcmp(sent_headers,
        "Authorization: Bearer tok${notavar}\nX-Cred: Owner \"A\" \\\nX-Pad: Front \"Door\"\nX-Method: Fingerprint\nX-Time: 2026-04-12T13:20:00.123Z\nX-Profile: Staff \"B\""));
 assert(!strcmp(sent_body,
        "{\"id\":\"0000000000000009-30\",\"p\":\"Staff \\\"B\\\"\",\"c\":\"Owner \\\"A\\\" \\\\\",\"k\":\"Front \\\"Door\\\"\",\"m\":\"Fingerprint\",\"t\":\"2026-04-12T13:20:00.123Z\"}"));
 assert(app.http_last_action==42 && app.http_last_event.sequence==30);

 /* Lock event: credential is the keypad's Lock button credential, keypad uses the
    Touch friendly name, and an unavailable receipt clock expands timestamp to empty text. */
 s->device_count=1;
 s->devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=1};
 publication_t lock_pub=fresh(31);
 lock_pub.keypad=UINT64_C(0xc00000000001); lock_pub.generation=1;
 lock_pub.credential_id=12; lock_pub.method=4;
 lock_pub.wall_time_available=false; lock_pub.wall_time_ms=INT64_C(1776000000999);
 run_worker(&lock_pub,1);
 assert(!strcmp(sent_body,
        "{\"id\":\"0000000000000009-31\",\"p\":\"\",\"c\":\"Main Lock\",\"k\":\"Front \\\"Door\\\"\",\"m\":\"Lock\",\"t\":\"\"}"));

 /* Default access (ADR-045): no credential entry, so the credential is the
    method and device reference, and the profile is the keypad's default one. */
 publication_t default_pub=fresh(34);
 default_pub.keypad=UINT64_C(0xc00000000001); default_pub.generation=1;
 default_pub.credential_id=77; default_pub.method=3; default_pub.profile=1; default_pub.default_access=true;
 default_pub.wall_time_available=false;
 run_worker(&default_pub,1);
 assert(!strcmp(sent_body,
        "{\"id\":\"0000000000000009-34\",\"p\":\"Staff \\\"B\\\"\",\"c\":\"Fingerprint 77\",\"k\":\"Front \\\"Door\\\"\",\"m\":\"Fingerprint\",\"t\":\"\"}"));

 /* A generation mismatch drops the stale label and falls back to the MAC. */
 s->devices[0].generation=2;
 lock_pub=fresh(32);
 lock_pub.keypad=UINT64_C(0xc00000000001); lock_pub.generation=2;
 lock_pub.credential_id=12; lock_pub.method=4;
 run_worker(&lock_pub,1);
 assert(!strcmp(sent_body,
        "{\"id\":\"0000000000000009-32\",\"p\":\"\",\"c\":\"\",\"k\":\"C0:00:00:00:00:01\",\"m\":\"Lock\",\"t\":\"\"}"));

 /* Manual Test semantics: own event ID, test receipt timestamp, Manual test, empty credential & keypad. */
 publication_t manual_pub=fresh(33);
 manual_pub.manual_test=true; manual_pub.wall_time_available=true;
 manual_pub.wall_time_ms=INT64_C(1776000000500);
 run_worker(&manual_pub,1);
 assert(!strcmp(sent_body,
        "{\"id\":\"0000000000000009-33\",\"p\":\"\",\"c\":\"\",\"k\":\"\",\"m\":\"Manual test\",\"t\":\"2026-04-12T13:20:00.500Z\"}"));

 expected_headers="Content-Type: text/plain";
 s->core.policy.actions[0].escape_mode=SKAC_ESCAPE_TEXT;
 pack(0,"event ${event_id}");
}
static void check_worker_lifecycle(void) {
 skac_action_t *action=&app.settings.core.policy.actions[0];
 app.http_requests=NULL; app.http_enabled=false; queue_creates=task_creates=worker_warnings=0;
 /* No enabled HTTP action: no queue, no stack. */
 action->disabled=true; start_http_if_configured_locked();
 assert(!app.http_enabled && !app.http_requests && !queue_creates && !task_creates);
 action->disabled=false;
 /* Queue allocation failure leaves HTTP unavailable and drops admission only. */
 fail_queue_create=true; start_http_if_configured_locked(); fail_queue_create=false;
 assert(app.http_enabled && !app.http_requests && queue_creates==1 && !task_creates && worker_warnings==1);
 const uint32_t dropped=app.http_dropped; (void)fresh(40); app.dispatch=(dispatch_context_t){.seen_ms=clock_ms};
 assert(!enqueue_http(NULL,1,(skac_event_id_t){.boot=9,.sequence=40},7) && app.http_dropped==dropped+1);
 /* Task creation failure releases its queue. */
 queue_deleted=false; fail_task_create=true; start_http_if_configured_locked(); fail_task_create=false;
 assert(!app.http_requests && queue_deleted && task_creates==1 && worker_warnings==2);
 /* The next commit retries and succeeds. */
 queue_deleted=false; start_http_if_configured_locked();
 assert(app.http_requests==&created_queue && task_creates==2 && !queue_deleted);
 /* A second commit with a live worker does not create another one. */
 start_http_if_configured_locked(); assert(queue_creates==3 && task_creates==2);
 assert(enqueue_http(NULL,1,(skac_event_id_t){.boot=9,.sequence=41},7) && created_queue.count==1);
 /* Disabling wakes the worker, which drains queued work (now disabled) and exits. */
 action->disabled=true; start_http_if_configured_locked();
 assert(!app.http_enabled && created_queue.count==2 && created_queue.items[1].reference==0);
 const unsigned sends=send_count; worker_deleted=false;
 run_queue(&created_queue);
 assert(worker_deleted && queue_deleted && !app.http_requests && send_count==sends && held_locks==0);
 /* Re-enabling after exit recreates the worker. */
 action->disabled=false; start_http_if_configured_locked();
 assert(app.http_requests==&created_queue && task_creates==3);
}
static void check_binary_restore_templates(void) {
 access_settings_t candidate; access_settings_init(&candidate,SKAC_TARGET_ESP32);
 candidate.core.policy.action_count=1;
 candidate.core.policy.actions[0]=(skac_action_t){.id=2,.kind=SKAC_ACTION_MQTT,.mqtt_reference=1};
 strcpy(candidate.actions[0].name,"notify");strcpy(candidate.actions[0].topic,"skac/event");
 strcpy(candidate.actions[0].payload,"${action_id}");
 const skac_config_t previous=candidate.hardware; const char *error=NULL;
 access_settings_t copy=candidate;
 assert(prepare_restored_profile(&copy,1,&previous,NULL,0,&error)==ESP_ERR_INVALID_ARG);
 assert(error && strstr(error,"template"));
 strcpy(candidate.actions[0].payload,"${keypad} ${credential} ${timestamp}"); copy=candidate; error=NULL;
 assert(prepare_restored_profile(&copy,1,&previous,NULL,0,&error)==ESP_OK && copy.revision==2);
}
static void check_tls_gate_deadline(void) {
 /* ADR-041 D3: an HTTP request must start within 10 s of its event; HTTPS
    waits for the shared TLS gate only within that budget, then rechecks. */
 pack_url(0,"https://127.0.0.1/test");
 unsigned sends=send_count; uint32_t dropped=app.http_dropped;
 /* 1. A 6 s gate wait still starts inside the deadline: sent with the gate held. */
 clock_ms=30000; publication_t request=fresh(40); tls_wait_ms=6000; tls_acquires=0;
 run_worker(&request,1);
 assert(send_count==sends+1 && tls_acquires==1 && tls_last_wait==10000 && !tls_held &&
        send_started_ms==36000 && !strcmp(sent_body,"event 0000000000000009-40"));
 /* 2. Second action of the same event, dequeued 3 s later behind the first:
       the former 2 s rule dropped it; the wait budget is what remains. */
 clock_ms=40000; request=fresh(41); clock_ms=43000; tls_wait_ms=0;
 run_worker(&request,1);
 assert(send_count==sends+2 && tls_last_wait==7000 && send_started_ms==43000 && !tls_held);
 /* 3. The gate is not obtained before the deadline: dropped, never sent late. */
 clock_ms=50000; request=fresh(42); clock_ms=54000; tls_timeout=true;
 run_worker(&request,1); tls_timeout=false;
 assert(send_count==sends+2 && tls_last_wait==6000 && app.http_dropped==dropped+1 && !tls_held);
 /* 4. A configuration commit during the wait is caught by the recheck under the gate. */
 clock_ms=60000; request=fresh(43); tls_wait_ms=500; tls_commit_during_wait=true;
 run_worker(&request,1); tls_commit_during_wait=false;
 assert(send_count==sends+2 && app.http_dropped==dropped+2 && !tls_held);
 /* 5. Wi-Fi session lost during the wait: dropped after the gate. */
 clock_ms=70000; request=fresh(44); request.station_session=2; tls_wait_ms=0;
 run_worker(&request,1);
 assert(send_count==sends+2 && app.http_dropped==dropped+3 && !tls_held);
 /* 6. Already past the deadline at dequeue: no gate wait at all. */
 clock_ms=80000; request=fresh(45); clock_ms=90001; tls_acquires=0;
 run_worker(&request,1);
 assert(send_count==sends+2 && tls_acquires==0 && app.http_dropped==dropped+4);
 /* 7. Exactly at 10 s after a wait: still admitted (inclusive bound). */
 clock_ms=100000; request=fresh(46); clock_ms=105000; tls_wait_ms=5000;
 run_worker(&request,1);
 assert(send_count==sends+3 && send_started_ms==110000 && !tls_held);
 /* 8. Plain HTTP never takes the gate and uses the same 10 s start bound. */
 pack_url(0,"http://127.0.0.1/test"); tls_acquires=0; tls_wait_ms=0;
 clock_ms=120000; request=fresh(47); clock_ms=129000; run_worker(&request,1);
 assert(send_count==sends+4 && tls_acquires==0);
 clock_ms=130000; request=fresh(48); clock_ms=140001; run_worker(&request,1);
 assert(send_count==sends+4 && app.http_dropped==dropped+5 && held_locks==0);
 pack(0,"event ${event_id}");
}
int main(void) {
 app.mutex=&mutex_token; app.edits=&edits_token; app.executor.armed=true; app.http_enabled=true;
 app.ingress_revision=7; station_session=3; online=true;
 skac_action_t *action=&app.settings.core.policy.actions[0];
 action->id=42; action->kind=SKAC_ACTION_HTTP; action->http_reference=1;
 app.settings.core.policy.action_count=1; app.settings.revision=7;
 pack(0,"event ${event_id}");
 check_queue_admission_and_expiry();
 check_mqtt_edit_gate_does_not_drop_http();
 check_response_accounting();
 check_expand_failure_drops_without_send();
 check_maximum_request_and_allocation_failure();
 check_request_released_during_edit();
 check_credential_triggered_http();
 check_worker_lifecycle();
 check_binary_restore_templates();
 check_tls_gate_deadline();
 /* Disabling the last HTTP action lets the idle worker release its queue and exit. */
 app.http_enabled=false; worker_deleted=queue_deleted=false;
 memset(&requests,0,sizeof(requests)); app.http_requests=&requests;
 run_worker(NULL,0);
 assert(worker_deleted&&queue_deleted&&app.http_requests==NULL&&held_locks==0);
 /* The HTTP worker, admission and lifecycle never take the MQTT edit gate. */
 assert(edit_attempts==0);
 puts("PASS HTTP worker: revoked/expired/offline/full-queue, MQTT gate coexistence, credential path, "
      "non-2xx/transport accounting, expansion drop, worker lifecycle, restore templates and TLS gate deadline");
 return 0;
}
"""


def main() -> None:
    build = Path(sys.argv[2])
    c_source = "\n".join((
        PRELUDE,
        extract("static const char *method_text(unsigned method)", definition=True),
        extract("static skac_method_t core_method("),
        extract("static void resolve_event_metadata_locked(const publication_t *pub,"),
        extract("static bool enqueue_http(void *context, uint16_t reference, skac_event_id_t event,"),
        extract("static void http_worker(void *arg)"),
        extract("static void start_http_if_configured_locked(void)", definition=True),
        extract("static esp_err_t prepare_restored_profile(access_settings_t *candidate, uint32_t revision,",
                definition=True),
        TEST,
    ))
    with tempfile.TemporaryDirectory(prefix="skac-http-worker-") as temp:
        source = Path(temp) / "http_worker.c"
        binary = Path(temp) / "http_worker"
        source.write_text(c_source)
        includes = [
            ROOT / "components/access_manager/include",
            ROOT / "components/skac_access/include",
            ROOT / "components/skac_access/private_include",
            ROOT / "components/skac_config/include",
            ROOT / "components/skac_hardware/include",
            ROOT / "components/skac_executor/include",
        ]
        json_include = Path(sys.argv[1]) / "cJSON"
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow", "-Wpedantic",
                   "-fsanitize=address,undefined", "-UNDEBUG"]
        command.extend(("-I", str(json_include)))
        for include in includes:
            command.extend(("-I", str(include)))
        command.append(str(source))
        for library in ("access_settings", "skac_executor", "skac_access", "skac_hardware",
                        "skac_config", "skac_json"):
            command.append(str(build / f"lib{library}.a"))
        command.extend(("-lm", "-o", str(binary)))
        subprocess.run(command, check=True)
        subprocess.run((str(binary),), check=True)


if __name__ == "__main__":
    main()
