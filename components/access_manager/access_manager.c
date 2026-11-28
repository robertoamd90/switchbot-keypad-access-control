// SPDX-License-Identifier: GPL-3.0-only
// Native composition of the existing registry/planner/executor. No wire decoder.
#include "access_manager.h"
#include "skac_event_internal.h"
#include "skac_executor.h"
#include "skac_console.h"
#include "mqtt_manager.h"
#include "wifi_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "nvs.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#define OBSERVED_MAX SKAC_MAX_CREDENTIALS
#define EVENT_QUEUE_MAX 32
#define MQTT_QUEUE_MAX 16
#define HISTORY_MAX 24
typedef struct {
    uint64_t keypad;
    uint32_t generation, reference, revision;
    unsigned method;
    uint64_t seen;
} input_t;
typedef struct {
    input_t input;
    uint64_t sequence;
    skac_decision_t decision;
    uint16_t actions;
    bool failed;
} observation_t;
typedef struct {
    char topic[ACCESS_TOPIC_SIZE], payload[ACCESS_PAYLOAD_SIZE];
} publication_t;
static struct {
    SemaphoreHandle_t mutex, edits;
    QueueHandle_t events, publications;
    access_settings_t settings;
    skac_executor_t executor;
    observation_t observed[OBSERVED_MAX], history[HISTORY_MAX];
    size_t observed_count, history_count;
    uint64_t boot, sequence, owned_pins;
    uint32_t dropped, ingress_revision;
    bool ready, storage_error, updating;
} app;
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time() / 1000; }
static const char *method_text(unsigned method)
{
    return method == 1 ? "PIN" : method == 2 ? "NFC" : method == 3 ? "Fingerprint" : "Lock";
}
static skac_method_t core_method(unsigned method)
{
    return method == 1   ? SKAC_METHOD_PIN
           : method == 2 ? SKAC_METHOD_NFC
           : method == 3 ? SKAC_METHOD_FINGERPRINT
                         : SKAC_METHOD_NONE;
}
static skac_hardware_policy_t hardware_policy(const skac_config_t *config)
{
    uint64_t pins = 0;
    for (size_t i = 0; i < config->output_count; i++)
        if (config->outputs[i].gpio >= 0 && config->outputs[i].gpio < 64)
            pins |= UINT64_C(1) << (unsigned)config->outputs[i].gpio;
    // Explicit runtime assignments declare module-exposed pins; reserved SoC
    // pins remain rejected. UI documents board wiring/pre-boot limitations.
    return skac_hardware_native_policy(pins, 0, true);
}
static bool write_output(void *context, uint8_t index, bool active)
{
    (void)context;
    const skac_output_t *output = &app.executor.config.outputs[index];
    const gpio_num_t pin = (gpio_num_t)output->gpio;
    if (gpio_set_level(pin, (uint32_t)(active != output->active_low)) != ESP_OK)
        return false;
    const uint64_t mask = UINT64_C(1) << (unsigned)pin;
    if (!(app.owned_pins & mask)) {
        if (gpio_set_direction(pin, GPIO_MODE_OUTPUT) != ESP_OK)
            return false;
        app.owned_pins |= mask;
    }
    return true;
}
static bool enqueue_mqtt(void *context, uint16_t reference, skac_event_id_t event,
                         uint64_t revision)
{
    (void)context;
    (void)event;
    (void)revision;
    if (!reference || reference > app.settings.core.policy.action_count)
        return false;
    const access_action_info_t *info = &app.settings.actions[reference - 1];
    publication_t publish = {0};
    snprintf(publish.topic, sizeof(publish.topic), "%s", info->topic);
    snprintf(publish.payload, sizeof(publish.payload), "%s", info->payload);
    return xQueueSend(app.publications, &publish, 0) == pdTRUE;
}
static const skac_action_providers_t providers = {.write_output = write_output,
                                                  .enqueue_mqtt = enqueue_mqtt};
// Caller holds mutex; local owner serializes executor changes/ticks/submissions.
static skac_result_t apply_settings(const access_settings_t *candidate)
{
    skac_hardware_policy_t hardware = hardware_policy(&candidate->hardware);
    if (access_settings_validate(candidate) != SKAC_OK ||
        skac_hardware_validate(&candidate->hardware, &hardware, NULL) != SKAC_OK)
        return SKAC_INVALID;
    const bool changed =
        !app.executor.configured ||
        memcmp(&candidate->hardware, &app.executor.config, sizeof(candidate->hardware));
    if (changed) {
        if (app.executor.configured && skac_executor_disarm(&app.executor) != SKAC_OK)
            return SKAC_PROVIDER_ERROR;
        if (skac_executor_configure(&app.executor, &candidate->hardware, &hardware,
                                    candidate->revision, &providers) != SKAC_OK)
            return SKAC_PROVIDER_ERROR;
    } else
        app.executor.policy_revision = candidate->revision;
    const uint64_t consumed = app.settings.core.last_sequence,
                   monotonic = app.settings.core.last_monotonic_ms;
    app.settings = *candidate;
    app.settings.core.boot_id = app.boot;
    app.settings.core.last_sequence = consumed;
    app.settings.core.last_monotonic_ms = monotonic;
    app.settings.core.keypad_count = (uint8_t)candidate->device_count;
    for (size_t i = 0; i < candidate->device_count; i++) {
        app.settings.core.keypads[i].keypad = candidate->devices[i].id;
        app.settings.core.keypads[i].generation = candidate->devices[i].generation;
    }
    app.settings.core.revision = candidate->revision;
    __atomic_store_n(&app.ingress_revision, candidate->revision, __ATOMIC_RELEASE);
    return app.executor.armed ? SKAC_OK : skac_executor_arm(&app.executor);
}
static esp_err_t persist(const access_settings_t *settings)
{
    cJSON *json = access_settings_export(settings);
    if (!json)
        return ESP_ERR_NO_MEM;
    char *body = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    if (!body)
        return ESP_ERR_NO_MEM;
    const size_t size = strlen(body) + 1;
    esp_err_t result = ESP_ERR_INVALID_SIZE;
    if (size <= ACCESS_STATE_MAX) {
        nvs_handle_t nvs;
        result = nvs_open_from_partition("config", "access", NVS_READWRITE, &nvs);
        if (result == ESP_OK) {
            result = nvs_set_blob(nvs, "state", body, size);
            if (result == ESP_OK)
                result = nvs_commit(nvs);
            nvs_close(nvs);
        }
    }
    cJSON_free(body);
    return result;
}
static void process(input_t input)
{
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    // Reject queued pre-edit/pre-removal events before they can recreate a binding.
    if (input.revision != app.settings.revision) {
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
        xSemaphoreGive(app.mutex);
        return;
    }
    size_t slot = app.settings.device_count;
    for (size_t i = 0; i < app.settings.device_count; i++)
        if (app.settings.devices[i].id == input.keypad) {
            slot = i;
            break;
        }
    if (slot == SKAC_MAX_KEYPADS) {
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
        xSemaphoreGive(app.mutex);
        return;
    }
    if (slot == app.settings.device_count ||
        app.settings.devices[slot].generation != input.generation) {
        if (skac_access_bind_keypad(&app.settings.core, input.keypad, input.generation,
                                    app.settings.core.revision) != SKAC_OK) {
            __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
            xSemaphoreGive(app.mutex);
            return;
        }
        if (slot == app.settings.device_count)
            ++app.settings.device_count;
        app.settings.devices[slot] =
            (access_device_t){.id = input.keypad, .generation = input.generation};
        app.settings.revision = (uint32_t)app.settings.core.revision;
        app.executor.policy_revision = app.settings.core.revision;
        __atomic_store_n(&app.ingress_revision, app.settings.revision, __ATOMIC_RELEASE);
    }
    if (app.sequence == UINT64_MAX) {
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
        xSemaphoreGive(app.mutex);
        return;
    }
    skac_verified_event_t verified = {
        .data = {.id = {app.boot, ++app.sequence},
                 .credential = {input.keypad, input.generation, core_method(input.method),
                                input.reference},
                 .kind = input.method == 4 ? SKAC_EVENT_LOCK : SKAC_EVENT_CREDENTIAL,
                 .session_generation = 1,
                 .monotonic_ms = now_ms()},
        .assurance = SKAC_INTERNAL_LIMITED_NATIVE};
    skac_action_plan_t plan;
    skac_decision_t decision = skac_access_evaluate_native(&app.settings.core, &verified, &plan);
    if (input.revision != app.settings.revision) {
        decision = SKAC_DENY_STALE_EVENT;
        plan.count = 0;
    }
    bool failed = false;
    uint16_t actions = 0;
    if (decision == SKAC_DECISION_ALLOW) {
        skac_execution_report_t report;
        failed = skac_executor_submit(&app.executor, &plan, now_ms(), &report) != SKAC_OK;
        actions = plan.count;
        if (!failed)
            for (size_t i = 0; i < report.count; i++)
                if (report.outcomes[i] == SKAC_ACTION_PROVIDER_FAILED ||
                    report.outcomes[i] == SKAC_ACTION_MQTT_DROPPED ||
                    report.outcomes[i] == SKAC_ACTION_SKIPPED_FAULT)
                    failed = true;
    }
    size_t index = app.observed_count;
    for (size_t i = 0; i < app.observed_count; i++)
        if (app.observed[i].input.keypad == input.keypad &&
            app.observed[i].input.generation == input.generation &&
            app.observed[i].input.method == input.method &&
            app.observed[i].input.reference == input.reference) {
            index = i;
            break;
        }
    if (index < OBSERVED_MAX) {
        app.observed[index] = (observation_t){input, app.sequence, decision, actions, failed};
        if (index == app.observed_count)
            ++app.observed_count;
    } else
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
    if (app.history_count == HISTORY_MAX) {
        memmove(app.history, app.history + 1, (HISTORY_MAX - 1) * sizeof(observation_t));
        --app.history_count;
    }
    app.history[app.history_count++] =
        (observation_t){input, app.sequence, decision, actions, failed};
    xSemaphoreGive(app.mutex);
}
static void worker(void *arg)
{
    (void)arg;
    input_t input;
    for (;;) {
        if (xQueueReceive(app.events, &input, pdMS_TO_TICKS(10)) == pdTRUE)
            process(input);
        xSemaphoreTake(app.mutex, portMAX_DELAY);
        (void)skac_executor_tick(&app.executor, now_ms());
        xSemaphoreGive(app.mutex);
    }
}
static void mqtt_worker(void *arg)
{
    (void)arg;
    bool network = false;
    publication_t publication;
    for (;;) {
        char ip[16];
        const bool available = wifi_get_sta_ip(ip, sizeof(ip));
        if (network != available) {
            network = available;
            mqtt_set_network_available(network);
        }
        if (xQueueReceive(app.publications, &publication, pdMS_TO_TICKS(250)) == pdTRUE &&
            mqtt_publish(publication.topic, publication.payload) < 0)
            skac_console_emit(SKAC_DIAG_MQTT_DROPPED, now_ms());
    }
}
esp_err_t access_manager_start(skac_target_t target)
{
    app.mutex = xSemaphoreCreateMutex();
    app.edits = xSemaphoreCreateMutex();
    app.events = xQueueCreate(EVENT_QUEUE_MAX, sizeof(input_t));
    app.publications = xQueueCreate(MQTT_QUEUE_MAX, sizeof(publication_t));
    if (!app.mutex || !app.edits || !app.events || !app.publications)
        return ESP_ERR_NO_MEM;
    access_settings_init(&app.settings, target);
    app.boot = ((uint64_t)esp_random() << 32) | esp_random();
    if (!app.boot)
        app.boot = 1;
    // access_settings_init established the empty, structurally valid policy.
    // Do not reinitialize its embedded core and erase hardware_generation.
    app.settings.core.boot_id = app.boot;
    skac_executor_init(&app.executor, app.boot);
    nvs_handle_t nvs;
    esp_err_t stored = nvs_open_from_partition("config", "access", NVS_READONLY, &nvs);
    if (stored == ESP_OK) {
        size_t size = 0;
        stored = nvs_get_blob(nvs, "state", NULL, &size);
        if (stored == ESP_OK && size > 0 && size <= ACCESS_STATE_MAX) {
            char *body = calloc(1, size + 1);
            access_settings_t *candidate = malloc(sizeof(*candidate));
            if (!body || !candidate) {
                stored = ESP_ERR_NO_MEM;
            } else {
                stored = nvs_get_blob(nvs, "state", body, &size);
                cJSON *json = stored == ESP_OK ? cJSON_Parse(body) : NULL;
                if (!json || access_settings_restore(json, target, candidate) != SKAC_OK)
                    stored = ESP_FAIL;
                else
                    app.settings = *candidate;
                cJSON_Delete(json);
            }
            free(candidate);
            free(body);
        } else if (stored == ESP_OK)
            stored = ESP_FAIL;
        nvs_close(nvs);
    }
    app.storage_error = stored != ESP_OK && stored != ESP_ERR_NVS_NOT_FOUND;
    if (app.storage_error)
        access_settings_init(&app.settings, target);
    if (apply_settings(&app.settings) != SKAC_OK) {
        access_settings_init(&app.settings, target);
        app.storage_error = true;
        return ESP_FAIL;
    }
    mqtt_init();
    if (xTaskCreate(worker, "local-access", 6144, NULL, 6, NULL) != pdPASS ||
        xTaskCreate(mqtt_worker, "mqtt-output", 4096, NULL, 3, NULL) != pdPASS)
        return ESP_ERR_NO_MEM;
    app.ready = true;
    skac_console_emit(SKAC_DIAG_FOUNDATION_READY, now_ms());
    return ESP_OK;
}
void access_manager_event(const uint8_t mac[6], uint32_t generation, unsigned method,
                          uint32_t reference)
{
    if (!app.ready || !mac || !generation || method < 1 || method > 4)
        return;
    uint64_t id = 0;
    for (int i = 5; i >= 0; i--)
        id = (id << 8) | mac[i];
    input_t input = {.keypad = id,
                     .generation = generation,
                     .reference = reference,
                     .method = method,
                     .seen = now_ms(),
                     .revision = __atomic_load_n(&app.ingress_revision, __ATOMIC_ACQUIRE)};
    if (xQueueSend(app.events, &input, 0) != pdTRUE)
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
}
cJSON *access_manager_export(void)
{
    if (!app.ready)
        return NULL;
    access_settings_t *snapshot = malloc(sizeof(*snapshot));
    observation_t *observed = malloc(sizeof(app.observed));
    if (!snapshot || !observed) {
        free(snapshot);
        free(observed);
        return NULL;
    }
    observation_t history[HISTORY_MAX];
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    *snapshot = app.settings;
    memcpy(observed, app.observed, sizeof(app.observed));
    memcpy(history, app.history, sizeof(history));
    const size_t history_count = app.history_count, count = app.observed_count;
    const bool fault = app.executor.fault, storage = app.storage_error, updating = app.updating;
    const uint32_t dropped = __atomic_load_n(&app.dropped, __ATOMIC_RELAXED);
    xSemaphoreGive(app.mutex);
    cJSON *root = access_settings_export(snapshot);
    if (!root) {
        free(snapshot);
        free(observed);
        return NULL;
    }
    cJSON *credentials = cJSON_GetObjectItemCaseSensitive(root, "credentials");
    for (size_t i = 0; i < count; i++) {
        const observation_t *v = &observed[i];
        char id[18];
        access_device_text(v->input.keypad, id);
        cJSON *item = NULL, *entry;
        cJSON_ArrayForEach(entry, credentials)
        {
            const cJSON *d = cJSON_GetObjectItemCaseSensitive(entry, "keypad"),
                        *g = cJSON_GetObjectItemCaseSensitive(entry, "generation"),
                        *m = cJSON_GetObjectItemCaseSensitive(entry, "method"),
                        *r = cJSON_GetObjectItemCaseSensitive(entry, "reference");
            if (!strcmp(d->valuestring, id) && g->valuedouble == v->input.generation &&
                !strcmp(m->valuestring, method_text(v->input.method)) &&
                r->valuedouble == v->input.reference) {
                item = entry;
                break;
            }
        }
        if (!item) {
            item = cJSON_CreateObject();
            cJSON_AddItemToArray(credentials, item);
            cJSON_AddStringToObject(item, "keypad", id);
            cJSON_AddNumberToObject(item, "generation", v->input.generation);
            cJSON_AddStringToObject(item, "method", method_text(v->input.method));
            cJSON_AddNumberToObject(item, "reference", v->input.reference);
            cJSON_AddStringToObject(item, "name", "");
            cJSON_AddBoolToObject(item, "enabled", false);
            cJSON_AddArrayToObject(item, "actions");
        }
        cJSON_AddNumberToObject(item, "last_event", (double)v->sequence);
        cJSON_AddNumberToObject(item, "last_seen_ms", (double)v->input.seen);
        cJSON_AddStringToObject(item, "decision",
                                v->decision == SKAC_DECISION_ALLOW ? "allowed" : "not authorized");
        cJSON_AddNumberToObject(item, "action_count", v->actions);
        cJSON_AddBoolToObject(item, "action_failed", v->failed);
    }
    cJSON *timeline = cJSON_AddArrayToObject(root, "history");
    for (size_t i = 0; i < history_count; i++) {
        const observation_t *v = &history[i];
        char id[18];
        access_device_text(v->input.keypad, id);
        cJSON *item = cJSON_CreateObject();
        cJSON_AddItemToArray(timeline, item);
        cJSON_AddStringToObject(item, "keypad", id);
        cJSON_AddNumberToObject(item, "generation", v->input.generation);
        cJSON_AddStringToObject(item, "method", method_text(v->input.method));
        cJSON_AddNumberToObject(item, "reference", v->input.reference);
        cJSON_AddNumberToObject(item, "uptime_ms", (double)v->input.seen);
        cJSON_AddStringToObject(item, "decision",
                                v->decision == SKAC_DECISION_ALLOW ? "allowed" : "not authorized");
        cJSON_AddNumberToObject(item, "actions", v->actions);
        cJSON_AddBoolToObject(item, "action_failed", v->failed);
    }
    char boot[17];
    snprintf(boot, sizeof(boot), "%016llx", (unsigned long long)app.boot);
    cJSON_AddStringToObject(root, "boot_id", boot);
    cJSON_AddNumberToObject(root, "uptime_ms", (double)now_ms());
    cJSON_AddBoolToObject(root, "fault", fault);
    cJSON_AddBoolToObject(root, "updating", updating);
    cJSON_AddBoolToObject(root, "storage_error", storage);
    cJSON_AddNumberToObject(root, "dropped", dropped);
    cJSON_AddStringToObject(root, "mqtt_status", mqtt_status_str(mqtt_get_status()));
    skac_hardware_policy_t policy = skac_hardware_native_policy(0, 0, true);
    cJSON *pins = cJSON_AddArrayToObject(root, "available_gpio");
    for (unsigned pin = 0; pin < 64; pin++)
        if (policy.output_gpio_mask & (UINT64_C(1) << pin)) {
            skac_config_t test;
            skac_config_defaults(snapshot->hardware.target, &test);
            test.generation = 1;
            test.output_count = 1;
            test.outputs[0] = (skac_output_t){
                .gpio = (int8_t)pin, .mode = SKAC_OUTPUT_PULSE, .pulse_ms = 1000, .name = "Probe"};
            policy.module_declared_mask = UINT64_C(1) << pin;
            if (skac_hardware_validate(&test, &policy, NULL) == SKAC_OK)
                cJSON_AddItemToArray(pins, cJSON_CreateNumber(pin));
        }
    free(observed);
    free(snapshot);
    cJSON_AddNumberToObject(root, "free_heap", (double)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(root, "largest_free_block",
                            (double)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    return root;
}
static esp_err_t change_settings(const cJSON *command, const char **error, uint64_t forgotten)
{
    *error = "Access configuration unavailable";
    if (!app.ready)
        return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(app.edits, 0) != pdTRUE) {
        *error = "Another configuration change is being saved";
        return ESP_ERR_INVALID_STATE;
    }
    access_settings_t *candidate = malloc(sizeof(*candidate));
    esp_err_t result = ESP_ERR_NO_MEM;
    if (!candidate)
        goto done;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    if(app.updating){xSemaphoreGive(app.mutex);*error="Firmware update in progress; outputs are paused";result=ESP_ERR_INVALID_STATE;goto done;}
    *candidate = app.settings;
    const uint32_t expected = app.settings.revision;
    xSemaphoreGive(app.mutex);
    const cJSON *revision = cJSON_GetObjectItemCaseSensitive(command, "revision");
    if (!forgotten && (!cJSON_IsNumber(revision) || revision->valuedouble != expected)) {
        *error = "Configuration changed. Refresh and try again.";
        result = ESP_ERR_INVALID_STATE;
        goto done;
    }
    if ((forgotten ? access_settings_forget(candidate, forgotten)
                   : access_settings_edit(candidate, command, error)) != SKAC_OK) {
        result = ESP_ERR_INVALID_ARG;
        goto done;
    }
    skac_hardware_policy_t hardware = hardware_policy(&candidate->hardware);
    skac_pin_error_t pin;
    if (skac_hardware_validate(&candidate->hardware, &hardware, &pin) != SKAC_OK) {
        *error = "GPIO is reserved, unavailable or conflicting. Check your module wiring.";
        result = ESP_ERR_INVALID_ARG;
        goto done;
    }
    // Flash/network work runs outside the local decision/output mutex.
    result = persist(candidate);
    if (result != ESP_OK) {
        *error = "Could not save configuration. No new settings were activated.";
        goto done;
    }
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    if (app.settings.revision != expected) {
        *candidate = app.settings;
        result = ESP_ERR_INVALID_STATE;
        *error = "Keypad association changed during save. Refresh and retry.";
    } else if ((forgotten && skac_executor_disarm(&app.executor) != SKAC_OK) ||
               apply_settings(candidate) != SKAC_OK) {
        *candidate = app.settings;
        result = ESP_FAIL;
        *error = "Output initialization failed; check wiring and device fault status.";
    } else {
        const cJSON *operation = cJSON_GetObjectItemCaseSensitive(command, "op");
        if (cJSON_IsString(operation) && !strcmp(operation->valuestring, "reset")) {
            app.observed_count = 0;
            app.history_count = 0;
        }
        if (forgotten) {
            for (size_t i = 0; i < app.observed_count;)
                if (app.observed[i].input.keypad == forgotten) {
                    memmove(&app.observed[i], &app.observed[i + 1],
                            (--app.observed_count - i) * sizeof(app.observed[0]));
                } else ++i;
            for (size_t i = 0; i < app.history_count;)
                if (app.history[i].input.keypad == forgotten) {
                    memmove(&app.history[i], &app.history[i + 1],
                            (--app.history_count - i) * sizeof(app.history[0]));
                } else ++i;
        }
        app.storage_error = false;
        result = ESP_OK;
        skac_console_emit(SKAC_DIAG_CONFIG_SAVED, now_ms());
    }
    xSemaphoreGive(app.mutex);
    if (result != ESP_OK && persist(candidate) != ESP_OK) {
        xSemaphoreTake(app.mutex, portMAX_DELAY);
        app.storage_error = true;
        xSemaphoreGive(app.mutex);
        *error = "Settings rollback could not be saved; inspect storage before rebooting.";
    }
done:
    free(candidate);
    xSemaphoreGive(app.edits);
    return result;
}

esp_err_t access_manager_edit(const cJSON *command, const char **error)
{
    return change_settings(command, error, 0);
}

esp_err_t access_manager_forget_keypad(const uint8_t mac[6])
{
    if (!mac) return ESP_ERR_INVALID_ARG;
    uint64_t id = 0;
    for (int i = 5; i >= 0; --i) id = (id << 8) | mac[i];
    if (!id) return ESP_ERR_INVALID_ARG;
    const char *error = NULL;
    return change_settings(NULL, &error, id);
}

esp_err_t access_manager_pause_outputs(bool paused)
{
    if (!app.ready)
        return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    const skac_result_t result =
        paused ? skac_executor_disarm(&app.executor)
               : (app.executor.armed ? SKAC_OK : skac_executor_arm(&app.executor));
    app.updating = paused;
    xSemaphoreGive(app.mutex);
    return result == SKAC_OK ? ESP_OK : ESP_FAIL;
}

cJSON *access_manager_config_export(void)
{
    if (!app.ready)
        return NULL;
    access_settings_t *snapshot = malloc(sizeof(*snapshot));
    if (!snapshot)
        return NULL;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    *snapshot = app.settings;
    xSemaphoreGive(app.mutex);
    cJSON *json = access_settings_export(snapshot);
    free(snapshot);
    return json;
}

bool access_manager_healthy(void)
{
    if(!app.ready)return false;
    xSemaphoreTake(app.mutex,portMAX_DELAY);const bool healthy=!app.storage_error&&!app.executor.fault;xSemaphoreGive(app.mutex);return healthy;
}
