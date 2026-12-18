# SPDX-License-Identifier: GPL-3.0-only
"""Compile selected access-manager functions from production with host RTOS fakes."""

from __future__ import annotations

import re
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "host"
PRODUCTION = ROOT / "components/access_manager/access_manager.c"
APP_MAIN = ROOT / "main/app_main.c"


def extract_function(source: str, signature: str) -> str:
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for offset in range(opening, len(source)):
        if source[offset] == "{":
            depth += 1
        elif source[offset] == "}":
            depth -= 1
            if depth == 0:
                return source[start : offset + 1]
    raise AssertionError(f"unterminated production function: {signature}")


PRELUDE = r"""
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "access_settings.h"
#include "access_expand.h"
#include "access_runtime_policy.h"
#include "mqtt_publish_gate.h"

#define MQTT_QUEUE_MAX 16
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
#define ESP_LOGW(tag, ...) ((void)(tag))
typedef enum { MQTT_STATUS_DISABLED, MQTT_STATUS_UP } mqtt_status_t;
typedef void *SemaphoreHandle_t;
typedef struct queue *QueueHandle_t;
typedef int BaseType_t;
typedef void (*TaskFunction_t)(void *);
"""

FIXTURE = r"""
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

static struct {
    SemaphoreHandle_t mutex, edits;
    QueueHandle_t events, publications;
    access_settings_t settings;
    dispatch_context_t dispatch;
    keypad_name_t keypad_names[SKAC_MAX_KEYPADS];
    uint32_t ingress_revision, mqtt_queued, mqtt_dropped;
    skac_event_id_t mqtt_last_event;
    uint8_t mqtt_last_outcome;
    bool ready;
} app;

struct queue { size_t depth, count; publication_t items[MQTT_QUEUE_MAX]; };
static struct queue mqtt_queue, local_queue;
static int mutex_token;
static pthread_mutex_t edit_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool queue_fail, task_fail, mqtt_init_result, published_under_lock;
static unsigned queue_create_calls, task_calls, deleted_queues, mqtt_init_calls, lock_depth;
static QueueHandle_t publications_at_take;
static TaskFunction_t task_function;
static void *task_argument;
static mqtt_status_t mqtt_status;
static bool wifi_online;
static uint64_t clock_ms;
static unsigned publish_calls, publishes;

static QueueHandle_t xQueueCreate(unsigned depth, size_t item_size)
{
    ++queue_create_calls;
    assert(depth == MQTT_QUEUE_MAX && item_size == sizeof(publication_t));
    if (queue_fail) return NULL;
    memset(&mqtt_queue, 0, sizeof(mqtt_queue));
    mqtt_queue.depth = depth;
    return &mqtt_queue;
}
static BaseType_t xQueueSend(QueueHandle_t queue, const void *item, uint32_t wait)
{
    assert(queue == &mqtt_queue && wait == 0);
    if (queue->count >= queue->depth) return pdFALSE;
    memcpy(&queue->items[queue->count++], item, sizeof(publication_t));
    return pdTRUE;
}
static void vQueueDelete(QueueHandle_t queue) { assert(queue == &mqtt_queue); ++deleted_queues; }
static BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, uint32_t wait)
{
    if (mutex == app.edits) {
        assert(wait == 0);
        const int result = pthread_mutex_trylock(&edit_mutex);
        assert(result == 0 || result == EBUSY);
        return result == 0 ? pdTRUE : pdFALSE;
    }
    assert(mutex == app.mutex && wait == portMAX_DELAY && lock_depth == 0);
    ++lock_depth;
    publications_at_take = app.publications;
    return pdTRUE;
}
static BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    if (mutex == app.edits) {
        assert(pthread_mutex_unlock(&edit_mutex) == 0);
        return pdTRUE;
    }
    assert(mutex == app.mutex && lock_depth == 1);
    --lock_depth;
    if (app.publications != publications_at_take) published_under_lock = true;
    return pdTRUE;
}
static BaseType_t xTaskCreate(TaskFunction_t function, const char *name, unsigned stack,
                              void *argument, unsigned priority, void *handle)
{
    (void)name; (void)stack; (void)priority; (void)handle;
    ++task_calls;
    // The executor must never see the queue before its consumer exists.
    assert(app.publications == NULL);
    if (task_fail) return 0;
    task_function = function;
    task_argument = argument;
    return pdPASS;
}
static bool mqtt_init(void) { ++mqtt_init_calls; return mqtt_init_result; }
static mqtt_status_t mqtt_get_status(void) { return mqtt_status; }
static void mqtt_worker(void *arg) { (void)arg; }

static uint64_t now_ms(void) { return clock_ms; }
static bool wifi_get_sta_ip(char *ip, size_t size)
{
    assert(ip && size >= 16);
    return wifi_online;
}

static void *attempt_edit(void *unused)
{
    (void)unused;
    // A real opposing thread must be excluded until the borrowed strings are consumed.
    assert(pthread_mutex_trylock(&edit_mutex) == EBUSY);
    // The local path can still acquire its mutex during the SDK call.
    assert(xSemaphoreTake(app.mutex, portMAX_DELAY) == pdTRUE);
    xSemaphoreGive(app.mutex);
    return NULL;
}

static int send_message(void *context, const char *topic, const char *payload)
{
    const publication_t *publication = context;
    const access_action_info_t *info = &app.settings.actions[publication->reference - 1u];
    assert(topic == info->topic && !strcmp(payload, info->payload));
    pthread_t writer;
    assert(pthread_create(&writer, NULL, attempt_edit, NULL) == 0);
    assert(pthread_join(writer, NULL) == 0);
    assert(strcmp(topic, "access/events") == 0 && strcmp(payload, "recognized") == 0);
    ++publishes;
    return 17;
}

static bool take_mqtt_lock(void *context) { (void)context; return true; }
static bool broker_ready(void *context) { (void)context; return mqtt_status == MQTT_STATUS_UP; }
static void release_mqtt_lock(void *context) { (void)context; }

static int mqtt_publish(const char *topic, const char *payload, mqtt_publish_guard_fn guard,
                        void *context)
{
    ++publish_calls;
    const mqtt_publish_gate_ops_t ops = {
        .context = context, .try_lock = take_mqtt_lock, .ready = broker_ready,
        .send = send_message, .unlock = release_mqtt_lock,
    };
    return mqtt_publish_gate_submit(&ops, topic, payload, guard, context);
}

static void reset_fixture(void)
{
    memset(&app, 0, sizeof(app));
    memset(&mqtt_queue, 0, sizeof(mqtt_queue));
    memset(&local_queue, 0, sizeof(local_queue));
    app.mutex = &mutex_token;
    app.edits = &edit_mutex;
    app.events = &local_queue;
    local_queue.count = 1; // A local keypad event is already waiting.
    app.ready = true;
    app.settings.core.policy.action_count = 1;
    app.settings.core.policy.actions[0].kind = SKAC_ACTION_MQTT;
    app.settings.core.policy.actions[0].mqtt_reference = 1;
    strcpy(app.settings.actions[0].topic, "access/events");
    strcpy(app.settings.actions[0].payload, "recognized");
    app.settings.revision = app.ingress_revision = 9;
    app.dispatch = (dispatch_context_t){.seen_ms = 1234};
    queue_fail = task_fail = published_under_lock = false;
    mqtt_init_result = true;
    queue_create_calls = task_calls = deleted_queues = mqtt_init_calls = lock_depth = 0;
    publications_at_take = NULL;
    task_function = NULL;
    task_argument = NULL;
    mqtt_status = MQTT_STATUS_UP;
    wifi_online = true;
    clock_ms = app.dispatch.seen_ms;
    publish_calls = publishes = 0;
}
"""


TESTS = r"""
static const skac_event_id_t event = {1, 1};

static void assert_local_ingress_untouched(void)
{
    assert(app.ready && app.events == &local_queue && local_queue.count == 1 && lock_depth == 0);
}

static void assert_mqtt_actions_drop(void)
{
    const uint32_t dropped = app.mqtt_dropped;
    assert(!enqueue_mqtt(NULL, 1, event, 9));
    assert(app.mqtt_dropped == dropped + 1 && app.mqtt_last_outcome == 3 && !app.mqtt_queued);
}

static void test_local_start_failure_skips_mqtt(void)
{
    reset_fixture();
    app.ready = false;
    access_manager_start_mqtt();
    assert(!mqtt_init_calls && !queue_create_calls && !task_calls && app.publications == NULL);
}

static void test_mqtt_init_failure_keeps_local_access(void)
{
    reset_fixture();
    mqtt_init_result = false;
    access_manager_start_mqtt();
    assert(mqtt_init_calls == 1 && !queue_create_calls && !task_calls && app.publications == NULL);
    assert_local_ingress_untouched();
    assert_mqtt_actions_drop();
}

static void test_mqtt_queue_failure_keeps_local_access(void)
{
    reset_fixture();
    queue_fail = true;
    access_manager_start_mqtt();
    assert(queue_create_calls == 1 && !task_calls && !deleted_queues && app.publications == NULL);
    assert_local_ingress_untouched();
    assert_mqtt_actions_drop();
}

static void test_mqtt_task_failure_frees_only_optional_queue(void)
{
    reset_fixture();
    task_fail = true;
    access_manager_start_mqtt();
    assert(task_calls == 1 && deleted_queues == 1 && app.publications == NULL);
    assert_local_ingress_untouched();
    assert_mqtt_actions_drop();
}

static void test_mqtt_success_publishes_live_queue_and_null_queue_drops(void)
{
    reset_fixture();
    assert_mqtt_actions_drop(); // Events before MQTT startup are dropped, not crashed on.
    access_manager_start_mqtt();
    assert(mqtt_init_calls == 1 && task_calls == 1 && !deleted_queues);
    assert(app.publications == &mqtt_queue && published_under_lock);
    assert(task_function == mqtt_worker && task_argument == app.publications);
    assert_local_ingress_untouched();
    assert(enqueue_mqtt(NULL, 1, event, 9));
    assert(mqtt_queue.count == 1 && app.mqtt_queued == 1 && app.mqtt_last_outcome == 1);
    const publication_t *queued = &mqtt_queue.items[0];
    assert(queued->reference == 1 && queued->revision == 9 && queued->received_ms == 1234);
    assert(queued->event.boot == event.boot && queued->event.sequence == event.sequence);
}

static void test_publication_gate(void)
{
    reset_fixture();
    access_manager_start_mqtt();
    assert(enqueue_mqtt(NULL, 1, event, 9));
    publication_t queued = mqtt_queue.items[0];

    // Edit in progress: zero-wait gate drops the entry.
    assert(pthread_mutex_lock(&edit_mutex) == 0);
    assert(mqtt_publish_if_edits_idle(&queued) < 0 && publishes == 0);
    assert(pthread_mutex_unlock(&edit_mutex) == 0);

    // Broker goes down after enqueue while Wi-Fi remains up.
    mqtt_status = MQTT_STATUS_DISABLED;
    assert(mqtt_publish_if_edits_idle(&queued) < 0 && publishes == 0);
    mqtt_status = MQTT_STATUS_UP;
    wifi_online = false;
    assert(mqtt_publish_if_edits_idle(&queued) < 0 && publishes == 0);
    wifi_online = true;
    clock_ms = queued.received_ms + ACCESS_EVENT_MAX_AGE_MS + 1u;
    assert(mqtt_publish_if_edits_idle(&queued) < 0 && publishes == 0);
    clock_ms = queued.received_ms + ACCESS_EVENT_MAX_AGE_MS;
    assert(mqtt_publish_if_edits_idle(&queued) == 0 && publishes == 1);
    assert_local_ingress_untouched();
}

static void test_action_reference_after_edit(void)
{
    reset_fixture();
    access_manager_start_mqtt();
    app.settings.core.policy.action_count = 2;
    app.settings.core.policy.actions[1] = (skac_action_t){.kind = SKAC_ACTION_MQTT, .mqtt_reference = 2};
    app.settings.actions[1] = app.settings.actions[0];
    strcpy(app.settings.actions[0].topic, "old/topic");
    assert(enqueue_mqtt(NULL, 1, event, 9));
    assert(enqueue_mqtt(NULL, 2, event, 9));

    // Deletion compacts the surviving action into the first array slot.
    assert(pthread_mutex_lock(&edit_mutex) == 0);
    app.settings.core.policy.action_count = 1;
    app.settings.core.policy.actions[0] = app.settings.core.policy.actions[1];
    app.settings.core.policy.actions[0].mqtt_reference = 1;
    app.settings.actions[0] = app.settings.actions[1];
    app.settings.revision = app.ingress_revision = 10;
    assert(pthread_mutex_unlock(&edit_mutex) == 0);
    assert(mqtt_publish_if_edits_idle(&mqtt_queue.items[0]) < 0 && publishes == 0);
    assert(mqtt_publish_if_edits_idle(&mqtt_queue.items[1]) < 0 && publishes == 0);
    assert(publish_calls == 0);
    assert(enqueue_mqtt(NULL, 1, event, 10));
    assert(mqtt_publish_if_edits_idle(&mqtt_queue.items[2]) == 0 && publishes == 1);

    publication_t invalid = mqtt_queue.items[2];
    invalid.reference = 0;
    assert(mqtt_publish_if_edits_idle(&invalid) < 0);
    invalid.reference = 2;
    assert(mqtt_publish_if_edits_idle(&invalid) < 0);
    app.settings.core.policy.actions[0].disabled = true;
    assert(mqtt_publish_if_edits_idle(&mqtt_queue.items[2]) < 0);
    app.settings.core.policy.actions[0] = (skac_action_t){.kind = SKAC_ACTION_SET_ACTIVE};
    assert(mqtt_publish_if_edits_idle(&mqtt_queue.items[2]) < 0 && publishes == 1);
    assert(publish_calls == 1);
}

int main(void)
{
    test_local_start_failure_skips_mqtt();
    test_mqtt_init_failure_keeps_local_access();
    test_mqtt_queue_failure_keeps_local_access();
    test_mqtt_task_failure_frees_only_optional_queue();
    test_mqtt_success_publishes_live_queue_and_null_queue_drops();
    test_publication_gate();
    test_action_reference_after_edit();
    puts("PASS MQTT startup and revision-bound publication with independent local ingress");
    return 0;
}
"""


def assert_in_order(text: str, *needles: str) -> None:
    positions = [text.index(needle) for needle in needles]
    assert positions == sorted(positions), needles


def main() -> None:
    source = PRODUCTION.read_text()
    # Local access startup must not depend on optional MQTT resources.
    start = extract_function(source, "esp_err_t access_manager_start(skac_target_t target)")
    assert "xTaskCreate(worker" in start and "app.ready = true" in start
    for forbidden in ("mqtt_init", "mqtt_worker", "app.publications"):
        assert forbidden not in start, forbidden
    app_main = extract_function(APP_MAIN.read_text(), "void app_main(void)")
    assert_in_order(app_main, "access_manager_start(", "touch_manager_start(",
                    "access_manager_start_mqtt(", "web_manager_start(")

    publication = re.search(r"typedef struct \{[^{}]*\} publication_t;", source)
    assert publication, "production publication_t definition missing"
    functions = [extract_function(source, signature) for signature in (
        "static void count_up(uint32_t *count)",
        "static const char *method_text(unsigned method)\n{",
        "static skac_method_t core_method(",
        "static void resolve_event_metadata_locked(const publication_t *pub,",
        "static bool enqueue_mqtt(void *context, uint16_t reference, skac_event_id_t event,",
        "static bool mqtt_publication_still_valid(void *context)",
        "static bool mqtt_try_edit_lock(void *context)",
        "static int mqtt_publish_under_edit_lock(void *context)",
        "static void mqtt_release_edit_lock(void *context)",
        "static int mqtt_publish_if_edits_idle(publication_t *publication)",
        "void access_manager_start_mqtt(void)",
    )]

    cache = (BUILD / "CMakeCache.txt").read_text()
    match = re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE)
    if not match:
        raise AssertionError("host build cache lacks the pinned cJSON source path")
    json_include = Path(match.group(1)) / "cJSON"
    program = "\n".join(["#define _POSIX_C_SOURCE 200809L", PRELUDE, publication.group(0), FIXTURE, *functions, TESTS])
    with tempfile.TemporaryDirectory(prefix="skac-access-startup-") as tmp:
        c_path = Path(tmp) / "test_access_startup_faults.c"
        binary = Path(tmp) / "test_access_startup_faults"
        c_path.write_text(program)
        includes = [
            ROOT / "components/access_manager/include",
            ROOT / "components/skac_access/include",
            ROOT / "components/skac_config/include",
            ROOT / "components/mqtt_manager/include",
            json_include,
        ]
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow", "-Wpedantic"]
        command += ["-pthread", "-fsanitize=address,undefined"]
        for include in includes:
            command += ["-I", str(include)]
        command += [str(c_path), str(BUILD / "libaccess_settings.a"), str(BUILD / "libskac_access.a"),
                    str(BUILD / "libskac_config.a"), str(BUILD / "libskac_json.a"), "-lm", "-o", str(binary)]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
