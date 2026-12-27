// SPDX-License-Identifier: GPL-3.0-only
// Native composition of the existing registry/planner/executor. No wire decoder.
#include <inttypes.h>
#include "access_manager.h"
#include "skac_event_internal.h"
#include "skac_executor.h"
#include "skac_console.h"
#include "skac_resources.h"
#include "mqtt_manager.h"
#include "access_history.h"
#include "access_persist.h"
#include "access_snapshot.h"
#include "access_runtime_policy.h"
#include "access_http_send.h"
#include "access_expand.h"
#include "access_view.h"
#include "wifi_manager.h"
#include "peripheral_manager.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "nvs.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <sys/time.h>
#define OBSERVED_MAX 32u
#define EVENT_QUEUE_MAX 32
#define MQTT_QUEUE_MAX 16
#define HTTP_QUEUE_MAX 8
// The verified TLS path exceeded 4 KiB in the C3 transport benchmark.
#define HTTP_WORKER_STACK_BYTES 6144
// Rate bound for retrying a failed MQTT client init/start on an unchanged network.
#define MQTT_START_RETRY_MS 10000u
#define ACCESS_PERSIST_CHUNK_SIZE 2048u
#define ACCESS_PERSIST_MAX_CHUNKS ((ACCESS_PERSIST_MAX + ACCESS_PERSIST_CHUNK_SIZE - 1u) / ACCESS_PERSIST_CHUNK_SIZE)
typedef struct {
    uint64_t keypad;
    uint32_t generation, reference, revision;
    unsigned method;
    uint64_t seen;
    int64_t wall_time_ms;
    bool wall_time_available;
} input_t;
typedef struct {
    uint16_t reference;
    uint32_t action_id;
    skac_event_id_t event;
    uint64_t received_ms;
    int64_t wall_time_ms;
    uint64_t keypad;
    uint32_t generation, credential_id;
    uint32_t revision, station_session;
    uint8_t method, decision; // decision captured at dispatch (ADR-041)
    bool wall_time_available, manual_test;
    // ADR-045: planning profile slot. With default_access the credential has
    // no entry and credential_id holds its device reference instead.
    uint8_t profile;
    bool default_access;
} publication_t;
typedef struct {
    uint64_t seen_ms;
    int64_t wall_time_ms;
    uint64_t keypad;
    uint32_t generation, credential_id; // device reference when default_access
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
    keypad_name_t keypad_names[SKAC_MAX_KEYPADS];
    skac_executor_t executor;
    peripheral_manager_t peripherals;
    bool peripheral_fault;
    // Only the fields read by the learning view (ADR-041): 40 B instead of 64 B.
    access_observed_t observed[OBSERVED_MAX];
    size_t observed_count;
    uint64_t boot, sequence, owned_pins;
    dispatch_context_t dispatch;
    uint32_t dropped, ingress_revision;
    uint32_t mqtt_queued, mqtt_submitted, mqtt_dropped;
    QueueHandle_t http_requests;
    bool http_enabled;
    uint32_t http_queued, http_submitted, http_responses, http_failed, http_dropped;
    skac_event_id_t http_last_event;
    uint32_t http_last_action;
    int http_last_status;
    uint8_t http_last_outcome;
    skac_event_id_t mqtt_last_event;
    uint8_t mqtt_last_outcome;
    uint32_t storage_bytes;
    nvs_handle_t used; // single-use consumption markers, cleared by each profile save
    // Editor token: starts from the random boot ID, so it never repeats after a
    // reboot, and moves with each single-use consumption.
    uint32_t consumed;
    // Manifest generation of the profile in NVS; a consumption marker records
    // it, and the next profile save (which holds the consumption) supersedes it.
    uint32_t profile_generation;
    bool ready, storage_error, updating;
} app;
ESP_EVENT_DEFINE_BASE(SKAC_RECOVERY_EVENTS);
static bool recovery_event_ready;
static void start_http_if_configured_locked(void);
static void recovery_event_handler(void *context, esp_event_base_t base, int32_t id, void *data)
{
    (void)context;(void)base;(void)id;
    if (!data || !app.ready) return;
    uint32_t revision;memcpy(&revision,data,sizeof(revision));
    xSemaphoreTake(app.mutex,portMAX_DELAY);
    const bool current=revision==app.settings.revision && app.settings.hardware.button_gpio>=0 && !app.peripheral_fault;
    xSemaphoreGive(app.mutex);
    // Runs on the existing event task; never on the local decision worker.
    if(current && !wifi_ap_is_active())wifi_start_ap();
}
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time() / 1000; }
static bool capture_wall_time(int64_t *wall_ms)
{
    struct timeval wall;
    if (gettimeofday(&wall, NULL) == 0 && wall.tv_sec >= ACCESS_WALL_TIME_MIN_SEC) {
        *wall_ms = (int64_t)wall.tv_sec * INT64_C(1000) + wall.tv_usec / 1000;
        return true;
    }
    *wall_ms = 0;
    return false;
}
static void set_keypad_name_locked(uint64_t id, uint32_t generation, const char *name)
{
    if (!id || !generation) return;
    size_t slot = SKAC_MAX_KEYPADS;
    for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++) {
        if (app.keypad_names[i].id == id) { slot = i; break; }
        if (!app.keypad_names[i].id && slot == SKAC_MAX_KEYPADS) slot = i;
    }
    if (slot == SKAC_MAX_KEYPADS) {
        for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++) {
            bool active = false;
            for (size_t j = 0; j < app.settings.device_count; j++)
                if (app.settings.devices[j].id == app.keypad_names[i].id) { active = true; break; }
            if (!active) { slot = i; break; }
        }
    }
    if (slot == SKAC_MAX_KEYPADS) return;
    app.keypad_names[slot].id = id;
    app.keypad_names[slot].generation = generation;
    if (name && skac_label_valid(name, sizeof(app.keypad_names[slot].name)))
        snprintf(app.keypad_names[slot].name, sizeof(app.keypad_names[slot].name), "%s", name);
    else
        app.keypad_names[slot].name[0] = 0;
}
static void clear_keypad_name_locked(uint64_t id)
{
    for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++)
        if (app.keypad_names[i].id == id)
            memset(&app.keypad_names[i], 0, sizeof(app.keypad_names[i]));
}
static const char *method_text(unsigned method);
static void resolve_event_metadata_locked(const publication_t *pub,
                                          char credential[ACCESS_LABEL_SIZE],
                                          char keypad[ACCESS_KEYPAD_NAME_SIZE],
                                          char profile[SKAC_PROFILE_NAME_SIZE])
{
    credential[0] = 0;
    keypad[0] = 0;
    profile[0] = 0;
    if (!pub || pub->manual_test) return;
    if (pub->profile && pub->profile <= SKAC_PROFILES)
        snprintf(profile, SKAC_PROFILE_NAME_SIZE, "%s",
                 app.settings.core.policy.profiles[pub->profile - 1u].name);
    if (pub->default_access)
        snprintf(credential, ACCESS_LABEL_SIZE, "%s %lu", method_text(pub->method),
                 (unsigned long)pub->credential_id);
    else if (pub->credential_id) {
        for (size_t i = 0; i < app.settings.core.policy.credential_count; i++) {
            const skac_credential_t *c = &app.settings.core.policy.credentials[i];
            if (c->id == pub->credential_id && c->key.keypad == pub->keypad &&
                c->key.pairing_generation == pub->generation) {
                snprintf(credential, ACCESS_LABEL_SIZE, "%s", c->label);
                break;
            }
        }
    }
    if (pub->keypad) {
        for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++) {
            if (app.keypad_names[i].id == pub->keypad &&
                app.keypad_names[i].generation == pub->generation &&
                skac_label_valid(app.keypad_names[i].name, sizeof(app.keypad_names[i].name))) {
                snprintf(keypad, ACCESS_KEYPAD_NAME_SIZE, "%s", app.keypad_names[i].name);
                break;
            }
        }
        if (!keypad[0])
            access_device_text(pub->keypad, keypad);
    }
}
static void count_up(uint32_t *count)
{
    if (*count != UINT32_MAX)
        ++*count;
}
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
static skac_hardware_policy_t hardware_policy(const access_settings_t *settings)
{
    return skac_hardware_native_policy(settings->board.gpio, settings->board.reserved_gpio,
                                       settings->board.configured);
}
static bool board_capable(const access_settings_t *settings)
{
    const skac_hardware_policy_t policy=hardware_policy(settings);
    return !((settings->board.gpio|settings->board.reserved_gpio)&~policy.valid_gpio_mask);
}
static bool write_output(void *context, uint8_t index, bool active)
{
    (void)context;
    const skac_output_t *output = &app.executor.config.outputs[index];
    if (output->disabled)
        return !active;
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
    if (!app.publications || !reference || reference > app.settings.core.policy.action_count ||
        revision != __atomic_load_n(&app.ingress_revision, __ATOMIC_ACQUIRE) ||
        mqtt_get_status() != MQTT_STATUS_UP) {
        count_up(&app.mqtt_dropped);
        app.mqtt_last_event = event;
        app.mqtt_last_outcome = 3;
        return false;
    }
    const publication_t publish = {
        .reference = reference,
        .event = event,
        .received_ms = app.dispatch.seen_ms,
        .wall_time_ms = app.dispatch.wall_time_ms,
        .keypad = app.dispatch.keypad,
        .generation = app.dispatch.generation,
        .credential_id = app.dispatch.credential_id,
        .revision = (uint32_t)revision,
        .method = app.dispatch.method,
        .decision = app.dispatch.decision,
        .wall_time_available = app.dispatch.wall_time_available,
        .manual_test = app.dispatch.manual_test,
        .profile = app.dispatch.profile,
        .default_access = app.dispatch.default_access,
    };
    if (xQueueSend(app.publications, &publish, 0) != pdTRUE) {
        count_up(&app.mqtt_dropped);
        app.mqtt_last_event = event;
        app.mqtt_last_outcome = 3;
        return false;
    }
    count_up(&app.mqtt_queued);
    app.mqtt_last_event = event;
    app.mqtt_last_outcome = 1;
    return true;
}
static bool enqueue_http(void *context, uint16_t reference, skac_event_id_t event,
                         uint64_t revision)
{
    (void)context;
    const uint32_t session = wifi_station_session();
    const skac_action_t *action = reference && reference <= app.settings.core.policy.action_count
        ? &app.settings.core.policy.actions[reference - 1u] : NULL;
    const publication_t request = {
        .reference = reference,
        .action_id = action ? action->id : 0,
        .event = event,
        .received_ms = app.dispatch.seen_ms,
        .wall_time_ms = app.dispatch.wall_time_ms,
        .keypad = app.dispatch.keypad,
        .generation = app.dispatch.generation,
        .credential_id = app.dispatch.credential_id,
        .revision = (uint32_t)revision,
        .station_session = session,
        .method = app.dispatch.method,
        .decision = app.dispatch.decision,
        .wall_time_available = app.dispatch.wall_time_available,
        .manual_test = app.dispatch.manual_test,
        .profile = app.dispatch.profile,
        .default_access = app.dispatch.default_access,
    };
    const bool queued = app.http_requests && session && action && action->kind==SKAC_ACTION_HTTP &&
        !action->disabled && revision==__atomic_load_n(&app.ingress_revision,__ATOMIC_ACQUIRE) &&
        xQueueSend(app.http_requests,&request,0)==pdTRUE;
    count_up(queued ? &app.http_queued : &app.http_dropped);
    app.http_last_event=event;
    app.http_last_action=request.action_id;
    app.http_last_status=0;
    app.http_last_outcome=queued ? 1 : 5;
    return queued;
}
static const skac_action_providers_t providers = {.write_output = write_output,
                                                  .enqueue_mqtt = enqueue_mqtt,
                                                  .enqueue_http = enqueue_http};
static bool mqtt_publication_still_valid(void *context)
{
    const publication_t *publication = context;
    char ip[16];
    const bool online = wifi_get_sta_ip(ip, sizeof(ip));
    return access_mqtt_publication_is_valid(
        publication->received_ms, now_ms(), publication->revision,
        __atomic_load_n(&app.ingress_revision, __ATOMIC_ACQUIRE), online);
}
static bool mqtt_try_edit_lock(void *context)
{
    (void)context;
    return app.edits && xSemaphoreTake(app.edits, 0) == pdTRUE;
}
static int mqtt_publish_under_edit_lock(void *context)
{
    const publication_t *publication = context;
    // The edit gate excludes profile changes until the synchronous publish
    // returns. Local event processing can continue under its own mutex.
    const skac_access_policy_t *policy = &app.settings.core.policy;
    if (publication->revision != app.settings.revision || !publication->reference ||
        publication->reference > policy->action_count)
        return -1;
    const size_t index = publication->reference - 1u;
    const skac_action_t *action = &policy->actions[index];
    if (action->kind != SKAC_ACTION_MQTT || action->disabled)
        return -1;
    const access_action_info_t *info = &app.settings.actions[index];
    char credential[ACCESS_LABEL_SIZE], keypad[ACCESS_KEYPAD_NAME_SIZE], profile[SKAC_PROFILE_NAME_SIZE];
    resolve_event_metadata_locked(publication, credential, keypad, profile);
    const access_expand_context_t ctx = {
        .event = publication->event,
        .credential = credential,
        .profile = profile,
        .keypad = keypad,
        .method = access_expand_method_text(core_method(publication->method),
                                            publication->method == 4,
                                            publication->manual_test),
        .wall_time_ms = publication->wall_time_ms,
        .wall_time_available = publication->wall_time_available,
        .decision = (skac_decision_t)publication->decision,
    };
    // The edit gate also keeps the saved payload allocated until this returns.
    const char *saved = access_mqtt_payload(info);
    const skac_escape_mode_t mode = (skac_escape_mode_t)action->escape_mode;
    size_t size = 0;
    if (access_expand_body(saved, mode, NULL, ACCESS_MQTT_EXPANDED_MAX + 1u, &ctx, &size) != ACCESS_EXPAND_OK)
        return -1;
    char *payload = malloc(size + 1u);
    if (!payload)
        return -1;
    const int message = access_expand_body(saved, mode, payload, size + 1u, &ctx, NULL) == ACCESS_EXPAND_OK
        ? mqtt_publish(info->topic, payload, mqtt_publication_still_valid, context) : -1;
    free(payload);
    return message;
}
static void mqtt_release_edit_lock(void *context)
{
    (void)context;
    xSemaphoreGive(app.edits);
}
static int mqtt_publish_if_edits_idle(publication_t *publication)
{
    const access_mqtt_edit_gate_ops_t gate = {
        .context = publication,
        .try_edit_lock = mqtt_try_edit_lock,
        .publish = mqtt_publish_under_edit_lock,
        .release_edit_lock = mqtt_release_edit_lock,
    };
    return access_mqtt_edit_gate_submit(&gate);
}
// Caller holds mutex; local owner serializes executor changes/ticks/submissions.
static skac_result_t apply_settings(const access_settings_t *candidate)
{
    skac_hardware_policy_t hardware = hardware_policy(candidate);
    if (access_settings_validate(candidate) != SKAC_OK || !board_capable(candidate) ||
        skac_hardware_validate(&candidate->hardware, &hardware, NULL) != SKAC_OK)
        return SKAC_INVALID;
    if (app.executor.fault) {
        app.executor.armed = false;
        return SKAC_PROVIDER_ERROR;
    }
    const bool roles_changed=!app.executor.configured ||
        candidate->hardware.led_gpio!=app.executor.config.led_gpio ||
        candidate->hardware.led_active_low!=app.executor.config.led_active_low ||
        candidate->hardware.button_gpio!=app.executor.config.button_gpio ||
        candidate->hardware.button_active_low!=app.executor.config.button_active_low;
    if(roles_changed && peripheral_manager_release(&app.peripherals)!=SKAC_OK){
        app.peripheral_fault=true;app.executor.armed=false;app.executor.fault=true;
        if(app.executor.configured)(void)skac_executor_disarm(&app.executor);
        return SKAC_PROVIDER_ERROR;
    }
    const skac_result_t configured=app.executor.configured?
        skac_executor_reconfigure(&app.executor,&candidate->hardware,&hardware,candidate->revision,&providers):
        skac_executor_configure(&app.executor,&candidate->hardware,&hardware,candidate->revision,&providers);
    if(configured!=SKAC_OK){
        app.executor.fault=true;app.executor.armed=false;
        if(app.executor.configured)(void)skac_executor_disarm(&app.executor);
        return SKAC_PROVIDER_ERROR;
    }
    // Reconfigure has already driven removed/changed outputs inactive with the
    // old mapping. Release only pads no longer owned by an enabled output, before
    // an optional system role takes over that pad. Retained outputs never flicker.
    uint64_t retained=0;
    for(size_t i=0;i<candidate->hardware.output_count;i++)
        if(!candidate->hardware.outputs[i].disabled)
            retained|=UINT64_C(1)<<(unsigned)candidate->hardware.outputs[i].gpio;
    const uint64_t released=app.owned_pins & ~retained;
    for(unsigned pin=0;pin<64;pin++)if(released&(UINT64_C(1)<<pin)){
        if(gpio_reset_pin((gpio_num_t)pin)!=ESP_OK){
            app.executor.fault=true;app.executor.armed=false;
            (void)skac_executor_disarm(&app.executor);return SKAC_PROVIDER_ERROR;
        }
        app.owned_pins&=~(UINT64_C(1)<<pin);
    }
    if(roles_changed){
        if(peripheral_manager_apply(&app.peripherals,&candidate->hardware,now_ms())!=SKAC_OK){
            app.peripheral_fault=true;app.executor.fault=true;app.executor.armed=false;
            (void)skac_executor_disarm(&app.executor);return SKAC_PROVIDER_ERROR;
        }
        app.peripheral_fault=false;
    }
    if(!app.executor.armed && skac_executor_arm(&app.executor)!=SKAC_OK){
        app.executor.fault=true;app.executor.armed=false;return SKAC_PROVIDER_ERROR;
    }
    const uint64_t consumed = app.settings.core.last_sequence,
                   monotonic = app.settings.core.last_monotonic_ms;
    if (candidate != &app.settings) {
        access_settings_release(&app.settings);
        access_settings_clone(&app.settings, candidate);
    }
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
    return SKAC_OK;
}
typedef struct {
    nvs_handle_t nvs;
    char bank;
    uint8_t *chunk;
    size_t used, index, total;
} access_persist_writer_t;
static bool access_persist_count(void *context, const uint8_t *data, size_t size)
{
    size_t *count = context;
    (void)data;
    if (size > ACCESS_PERSIST_MAX - *count)
        return false;
    *count += size;
    return true;
}
typedef struct {
    char bank;
    uint8_t count;
    uint32_t size, generation;
} access_persist_manifest_t;
static bool access_manifest_read(nvs_handle_t nvs, access_persist_manifest_t *manifest,
                                 bool *present)
{
    uint8_t bytes[20];
    size_t size = 0;
    esp_err_t result = nvs_get_blob(nvs, "manifest", NULL, &size);
    *present = result != ESP_ERR_NVS_NOT_FOUND;
    if (result == ESP_ERR_NVS_NOT_FOUND)
        return true;
    if (result != ESP_OK || size != sizeof(bytes))
        return false;
    result = nvs_get_blob(nvs, "manifest", bytes, &size);
    if (result != ESP_OK || size != sizeof(bytes) || memcmp(bytes, "SKAM", 4) ||
        bytes[4] != 1 || (bytes[5] != 'a' && bytes[5] != 'b') || !bytes[6] || bytes[7] ||
        skac_crc32(bytes, 16) !=
            ((uint32_t)bytes[16] | (uint32_t)bytes[17] << 8 |
             (uint32_t)bytes[18] << 16 | (uint32_t)bytes[19] << 24))
        return false;
    manifest->bank = (char)bytes[5];
    manifest->count = bytes[6];
    manifest->size = (uint32_t)bytes[8] | (uint32_t)bytes[9] << 8 |
                     (uint32_t)bytes[10] << 16 | (uint32_t)bytes[11] << 24;
    manifest->generation = (uint32_t)bytes[12] | (uint32_t)bytes[13] << 8 |
                           (uint32_t)bytes[14] << 16 | (uint32_t)bytes[15] << 24;
    return manifest->size && manifest->size <= ACCESS_PERSIST_MAX && manifest->generation &&
           manifest->count == (manifest->size + ACCESS_PERSIST_CHUNK_SIZE - 1u) /
                                  ACCESS_PERSIST_CHUNK_SIZE &&
           manifest->count <= ACCESS_PERSIST_MAX_CHUNKS;
}

typedef struct {
    nvs_handle_t nvs;
    char bank;
    size_t size, position, chunk_position, chunk_length;
    unsigned chunk_index;
    uint8_t *chunk;
} access_persist_reader_t;
static void history_action_append(char *out,size_t capacity,size_t *used,const skac_action_t *action);
esp_err_t access_manager_test_action(const cJSON *request,cJSON **feedback,const char **error)
{
    if(feedback)*feedback=NULL;
    if(error)*error="Action testing is unavailable.";
    if(!feedback || !error || !request || !app.ready)return ESP_ERR_INVALID_STATE;
    const cJSON *id=cJSON_GetObjectItemCaseSensitive(request,"id"),
        *revision=cJSON_GetObjectItemCaseSensitive(request,"revision"),
        *confirm=cJSON_GetObjectItemCaseSensitive(request,"confirm");
    if(!cJSON_IsObject(request) || cJSON_GetArraySize(request)!=3 || !cJSON_IsTrue(confirm) ||
       !cJSON_IsNumber(id) || !(id->valuedouble>=1 && id->valuedouble<=UINT32_MAX) ||
       (double)(uint32_t)id->valuedouble!=id->valuedouble ||
       !cJSON_IsNumber(revision) || !(revision->valuedouble>=1 && revision->valuedouble<UINT32_MAX) ||
       (double)(uint32_t)revision->valuedouble!=revision->valuedouble){
        *error="Confirm a saved action ID and current configuration revision; editor values cannot be tested.";
        return ESP_ERR_INVALID_ARG;
    }
    if(xSemaphoreTake(app.edits,0)!=pdTRUE){*error="Configuration is changing. Retry the test.";return ESP_ERR_INVALID_STATE;}
    // A Manual Test plan holds exactly one saved action: a fixed one-entry
    // buffer on this stack, no heap (ADR-041). Feedback is allocated BEFORE an effect.
    skac_planned_action_t plan_entry[1];
    skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_entry)};
    cJSON *reply=cJSON_CreateObject();
    if(!reply || !cJSON_AddBoolToObject(reply,"ok",true) ||
       !cJSON_AddBoolToObject(reply,"saved_action",true) ||
       !cJSON_AddBoolToObject(reply,"success",false) ||
       !cJSON_AddNumberToObject(reply,"id",id->valuedouble) ||
       !cJSON_AddNumberToObject(reply,"revision",revision->valuedouble) ||
       !cJSON_AddNumberToObject(reply,"outcome",0) ||
       !cJSON_AddNumberToObject(reply,"sequence",0) ||
       !cJSON_AddBoolToObject(reply,"history_recorded",false)){
        cJSON_Delete(reply);xSemaphoreGive(app.edits);
        *error="Not enough memory to test this action. No action was run.";return ESP_ERR_NO_MEM;
    }
    esp_err_t result=ESP_ERR_INVALID_STATE;
    bool edit_locked = true;
    access_history_record_t record={0};bool record_ready=false;
    xSemaphoreTake(app.mutex,portMAX_DELAY);
    if(app.settings.revision!=(uint32_t)revision->valuedouble){
        *error="Configuration changed. Reload the saved action before testing.";goto done;
    }
    size_t index=app.settings.core.policy.action_count;
    for(size_t i=0;i<app.settings.core.policy.action_count;i++)
        if(app.settings.core.policy.actions[i].id==(uint32_t)id->valuedouble){index=i;break;}
    if(index==app.settings.core.policy.action_count){*error="The saved action no longer exists.";goto done;}
    if(app.sequence==UINT64_MAX){*error="Event sequence limit reached. Restart before testing.";goto done;}
    const skac_action_t action=app.settings.core.policy.actions[index];
    const uint64_t now=now_ms();
    int64_t wall_ms = 0;
    const bool wall_ok = capture_wall_time(&wall_ms);
    record=(access_history_record_t){.boot_id=app.boot,.sequence=++app.sequence,
        .uptime_ms=now,.wall_time_ms=wall_ms,.time_valid=wall_ok,
        .manual_test=true,.action_count=1,.action_ids_known=true,.failed=true};
    record.action_ids[0]=action.id;snprintf(record.label,sizeof(record.label),"Manual action test");
    size_t text_used=0;history_action_append(record.actions,sizeof(record.actions),&text_used,&action);
    record_ready=true;
    if(app.updating){*error="Firmware update in progress. Action testing is paused.";goto done;}
    if(app.storage_error || app.executor.fault || !app.executor.armed){*error="Controller outputs are paused or faulted. Resolve the fault before testing.";goto done;}
    if(action.disabled){*error="This saved action is disabled. Enable and save it before testing.";goto done;}
    if(action.kind!=SKAC_ACTION_MQTT && action.kind!=SKAC_ACTION_HTTP &&
       (action.output_index>=app.settings.hardware.output_count || app.settings.hardware.outputs[action.output_index].disabled)){
        *error="The output is disabled or unavailable in the board template.";goto done;
    }
    plan.event_id=(skac_event_id_t){app.boot,record.sequence};plan.decision=SKAC_DECISION_ALLOW;
    plan.policy_revision=app.settings.revision;plan.hardware_generation=app.settings.hardware.generation;
    plan.count=1;plan.actions[0]=(skac_planned_action_t){.rule_id=UINT32_MAX,.action=action};
    app.dispatch = (dispatch_context_t){
        .seen_ms = now,
        .wall_time_ms = wall_ms,
        .wall_time_available = wall_ok,
        .decision = SKAC_DECISION_ALLOW,
        .manual_test = true,
    };
    skac_action_outcome_t outcome[1];
    skac_execution_report_t report={SKAC_REPORT_BUFFER(outcome)};
    if (action.kind == SKAC_ACTION_MQTT || action.kind == SKAC_ACTION_HTTP) {
        // The worker can run as soon as the queue is posted. Release the edit
        // gate first, while app.mutex still protects the profile and executor.
        xSemaphoreGive(app.edits);
        edit_locked = false;
    }
    const skac_result_t executed=skac_executor_submit(&app.executor,&plan,now,&report);
    record.decision=executed==SKAC_OK || report.count?SKAC_DECISION_ALLOW:SKAC_DENY_INVALID;
    record.action_outcomes[0]=report.count?(uint8_t)report.outcomes[0]:SKAC_ACTION_NOT_RUN;
    record.failed=executed!=SKAC_OK || record.action_outcomes[0]==SKAC_ACTION_MQTT_DROPPED ||
        record.action_outcomes[0]==SKAC_ACTION_HTTP_DROPPED ||
        record.action_outcomes[0]==SKAC_ACTION_PROVIDER_FAILED || record.action_outcomes[0]==SKAC_ACTION_SKIPPED_FAULT;
    cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(reply,"outcome"),record.action_outcomes[0]);
    cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(reply,"sequence"),(double)record.sequence);
    cJSON_SetBoolValue(cJSON_GetObjectItemCaseSensitive(reply,"success"),!record.failed);
    result=ESP_OK;
done:
    xSemaphoreGive(app.mutex);
    if (edit_locked)
        xSemaphoreGive(app.edits);
    const bool recorded=record_ready && access_history_record(&record);
    if(result==ESP_OK){cJSON_SetBoolValue(cJSON_GetObjectItemCaseSensitive(reply,"history_recorded"),recorded);*feedback=reply;}
    else cJSON_Delete(reply);
    return result;
}
static bool access_persist_load(nvs_handle_t nvs, const access_persist_manifest_t *manifest,
                                skac_target_t target, access_settings_t *settings);
static bool access_persist_read_chunk(void *context, uint8_t *out, size_t size)
{
    access_persist_reader_t *reader = context;
    while (size) {
        if (reader->chunk_position == reader->chunk_length) {
            if (reader->position >= reader->size)
                return false;
            char key[8];
            snprintf(key, sizeof(key), "%c%02u", reader->bank, reader->chunk_index++);
            reader->chunk_length = reader->size - reader->position;
            if (reader->chunk_length > ACCESS_PERSIST_CHUNK_SIZE)
                reader->chunk_length = ACCESS_PERSIST_CHUNK_SIZE;
            size_t actual = reader->chunk_length;
            if (nvs_get_blob(reader->nvs, key, reader->chunk, &actual) != ESP_OK ||
                actual != reader->chunk_length)
                return false;
            reader->chunk_position = 0;
        }
        size_t take = reader->chunk_length - reader->chunk_position;
        if (take > size)
            take = size;
        memcpy(out, reader->chunk + reader->chunk_position, take);
        reader->chunk_position += take;
        reader->position += take;
        out += take;
        size -= take;
    }
    return true;
}

static bool access_persist_write_chunk(void *context, const uint8_t *data, size_t size)
{
    access_persist_writer_t *state = context;
    while (size) {
        const size_t take = size < ACCESS_PERSIST_CHUNK_SIZE - state->used
                                ? size : ACCESS_PERSIST_CHUNK_SIZE - state->used;
        memcpy(state->chunk + state->used, data, take);
        state->used += take;
        state->total += take;
        data += take;
        size -= take;
        if (state->used == ACCESS_PERSIST_CHUNK_SIZE) {
            char key[8];
            snprintf(key, sizeof(key), "%c%02u", state->bank, (unsigned)state->index);
            if (nvs_set_blob(state->nvs, key, state->chunk, state->used) != ESP_OK)
                return false;
            ++state->index;
            state->used = 0;
        }
    }
    return true;
}

static bool access_persist_compare_chunk(void *context, const uint8_t *data, size_t size)
{
    uint8_t actual[128];
    while (size) {
        const size_t take = size < sizeof(actual) ? size : sizeof(actual);
        if (!access_persist_read_chunk(context, actual, take) || memcmp(data, actual, take))
            return false;
        size -= take;
        data += take;
    }
    return true;
}

// The edit owns the chunk through staging, activation and any durable rollback.
static esp_err_t persist_profile(const access_settings_t *settings, const access_snapshot_t *snapshot,
                                 uint8_t *chunk)
{
    const size_t chunk_size = ACCESS_PERSIST_CHUNK_SIZE;
    nvs_handle_t nvs;
    esp_err_t result = nvs_open_from_partition("config", "access", NVS_READWRITE, &nvs);
    if (result != ESP_OK)
        return result;
    access_persist_manifest_t current = {0};
    bool manifest_present = false;
    if (!access_manifest_read(nvs, &current, &manifest_present)) {
        result = ESP_FAIL;
        goto persist_done;
    }
    if (manifest_present && current.generation == UINT32_MAX) {
        result = ESP_ERR_INVALID_STATE;
        goto persist_done;
    }
    access_persist_writer_t writer = {
        .nvs = nvs,
        .bank = manifest_present ? (current.bank == 'a' ? 'b' : 'a') : 'a',
        .chunk = chunk,
    };
    // Reclaim only the inactive bank before staging. If anything later fails,
    // the manifest still selects the intact active bank.
    for (unsigned index = 0; index < ACCESS_PERSIST_MAX_CHUNKS; index++) {
        char key[8];
        snprintf(key, sizeof(key), "%c%02u", writer.bank, index);
        const esp_err_t erased = nvs_erase_key(nvs, key);
        if (erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) {
            result = erased;
            goto persist_done;
        }
    }
    result = nvs_commit(nvs);
    if (result != ESP_OK)
        goto persist_done;
    size_t counted_size = 0, expected_size = 0;
    if (!(snapshot ? access_snapshot_replay(snapshot, access_persist_count, &counted_size,
                                             &expected_size)
                   : access_persist_encode_stream(settings, access_persist_count, &counted_size,
                                                   &expected_size))) {
        result = ESP_ERR_INVALID_SIZE;
        goto persist_done;
    }
    if (counted_size != expected_size) {
        result = ESP_FAIL;
        goto persist_done;
    }
    nvs_stats_t stats;
    if (nvs_get_stats("config", &stats) != ESP_OK) {
        result = ESP_FAIL;
        goto persist_done;
    }
    size_t required_entries = 2u; // manifest
    size_t remaining = expected_size;
    while (remaining) {
        const size_t blob_size = remaining > chunk_size ? chunk_size : remaining;
        required_entries += (blob_size + 31u) / 32u + 2u;
        remaining -= blob_size;
    }
    required_entries += 128u; // NVS page/GC headroom; history has its own budget gate.
    if (stats.free_entries < required_entries) {
        result = ESP_ERR_NVS_NOT_ENOUGH_SPACE;
        goto persist_done;
    }
    size_t size = 0;
    if (!(snapshot ? access_snapshot_replay(snapshot, access_persist_write_chunk, &writer, &size)
                   : access_persist_encode_stream(settings, access_persist_write_chunk, &writer, &size))) {
        result = ESP_ERR_INVALID_SIZE;
        goto persist_done;
    }
    if (writer.used) {
        char key[8];
        snprintf(key, sizeof(key), "%c%02u", writer.bank, (unsigned)writer.index);
        result = nvs_set_blob(nvs, key, writer.chunk, writer.used);
        if (result != ESP_OK)
            goto persist_done;
        ++writer.index;
    }
    if (writer.total != size || writer.index > ACCESS_PERSIST_MAX_CHUNKS) {
        result = ESP_ERR_INVALID_SIZE;
        goto persist_done;
    }
    // Clear only stale chunks in the inactive bank. The active bank remains
    // complete until the new manifest is durably committed.
    for (unsigned index = (unsigned)writer.index; index < ACCESS_PERSIST_MAX_CHUNKS; index++) {
        char key[8];
        snprintf(key, sizeof(key), "%c%02u", writer.bank, index);
        const esp_err_t erased = nvs_erase_key(nvs, key);
        if (erased != ESP_OK && erased != ESP_ERR_NVS_NOT_FOUND) {
            result = erased;
            goto persist_done;
        }
    }
    result = nvs_commit(nvs);
    if (result != ESP_OK)
        goto persist_done;
    access_persist_manifest_t staged = {
        .bank = writer.bank,
        .count = (uint8_t)writer.index,
        .size = (uint32_t)size,
        .generation = manifest_present ? current.generation + 1u : 1u,
    };
    access_persist_reader_t reader = {
        .nvs = nvs, .bank = staged.bank, .size = staged.size, .chunk = chunk,
    };
    // Compare the validated encoding byte-for-byte, without decoding another
    // set of external allocations or replacing the caller's candidate.
    size_t verified_size = 0;
    const bool verified = snapshot ?
        access_snapshot_matches(snapshot, access_persist_read_chunk, &reader) :
        access_persist_encode_stream(settings, access_persist_compare_chunk, &reader, &verified_size);
    if (!verified || reader.position != staged.size) {
        result = ESP_ERR_INVALID_CRC;
        goto persist_done;
    }
    uint8_t next[20] = {'S', 'K', 'A', 'M', 1, (uint8_t)writer.bank,
                        (uint8_t)writer.index, 0};
    for (unsigned i = 0; i < 4; i++) {
        next[8 + i] = (uint8_t)((uint32_t)size >> (i * 8));
        next[12 + i] = (uint8_t)((manifest_present ? current.generation + 1u : 1u) >> (i * 8));
    }
    const uint32_t metadata_crc = skac_crc32(next, 16);
    for (unsigned i = 0; i < 4; i++)
        next[16 + i] = (uint8_t)(metadata_crc >> (i * 8));
    result = nvs_set_blob(nvs, "manifest", next, sizeof(next));
    if (result == ESP_OK)
        result = nvs_commit(nvs);
    if (result != ESP_OK) {
        access_persist_manifest_t readback = {0};
        bool present = false;
        if (access_manifest_read(nvs, &readback, &present) && present &&
            readback.bank == staged.bank && readback.count == staged.count &&
            readback.size == staged.size && readback.generation == staged.generation)
            result = ESP_OK; // Commit outcome was ambiguous, but the new manifest is durable.
    }
    if (result == ESP_OK) {
        // The saved profile now holds every consumed single-use credential as
        // disabled (consumption and saves both hold app.edits). Markers are now
        // superseded by generation; erasing them is housekeeping only.
        app.profile_generation = staged.generation;
        if (app.used && nvs_erase_all(app.used) == ESP_OK)
            (void)nvs_commit(app.used);
        __atomic_store_n(&app.storage_bytes, (uint32_t)size, __ATOMIC_RELEASE);
    }
persist_done:
    nvs_close(nvs);
    return result;
}
static void history_action_append(char *out, size_t capacity, size_t *used,
                                 const skac_action_t *action)
{
    const char *name="Action";
    char pulse[32];
    snprintf(pulse,sizeof(pulse),"pulse %lu ms",(unsigned long)action->pulse_ms);
    const char *kind=action->kind==SKAC_ACTION_PULSE?pulse:
        action->kind==SKAC_ACTION_SET_ACTIVE?"ON":action->kind==SKAC_ACTION_SET_INACTIVE?"OFF":
        action->kind==SKAC_ACTION_TOGGLE?"Toggle":action->kind==SKAC_ACTION_MQTT?"MQTT publish":
        action->kind==SKAC_ACTION_HTTP?"HTTP request":"unknown";
    for(size_t i=0;i<app.settings.core.policy.action_count;i++)
        if(app.settings.core.policy.actions[i].id==action->id){
            if(app.settings.actions[i].name[0])name=app.settings.actions[i].name;
            break;
        }
    if (*used >= capacity)
        return;
    const int written = snprintf(out + *used, capacity - *used, "%s%s [%s]",
                                 *used ? ", " : "", name, kind);
    if (written > 0) {
        const size_t remaining = capacity - *used;
        size_t appended = (size_t)written < remaining ? (size_t)written : remaining - 1;
        *used += appended;
        out[*used] = '\0';
        while (*used && !skac_label_valid(out, capacity))
            out[--*used] = '\0';
    }
}
static bool access_persist_load(nvs_handle_t nvs, const access_persist_manifest_t *manifest,
                                skac_target_t target, access_settings_t *settings)
{
    uint8_t *chunk = malloc(ACCESS_PERSIST_CHUNK_SIZE);
    if (!chunk)
        return false;
    access_persist_reader_t reader = {
        .nvs = nvs,
        .bank = manifest->bank,
        .size = manifest->size,
        .chunk = chunk,
    };
    const bool loaded = access_persist_decode_stream(manifest->size, target,
                                                     access_persist_read_chunk, &reader, settings);
    free(chunk);
    return loaded;
}
static uint64_t keypad_id(const uint8_t mac[6])
{
    uint64_t id = 0;
    for (int i = 5; i >= 0; --i)
        id = (id << 8) | mac[i];
    return id;
}

// Both edit and owner locks are held. Existing output states and timers stay intact.
static skac_result_t bind_keypad_locked(uint64_t id, uint32_t generation)
{
    skac_result_t result = access_settings_bind_keypad(&app.settings, id, generation);
    if (result == SKAC_OK) {
        app.executor.policy_revision = app.settings.revision;
        __atomic_store_n(&app.ingress_revision, app.settings.revision, __ATOMIC_RELEASE);
    }
    return result;
}

bool access_manager_keypad_suspended(const uint8_t mac[6])
{
    if (!mac || !app.ready)
        return false;
    const uint64_t id = keypad_id(mac);
    bool suspended = false;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    for (size_t i = 0; i < app.settings.device_count; i++)
        if (app.settings.devices[i].id == id)
            suspended = app.settings.devices[i].suspended;
    xSemaphoreGive(app.mutex);
    return suspended;
}

esp_err_t access_manager_reconcile_keypad(const uint8_t mac[6], uint32_t generation, const char *name)
{
    if (!mac || !app.ready)
        return ESP_ERR_INVALID_STATE;
    const uint64_t id = keypad_id(mac);
    xSemaphoreTake(app.edits, portMAX_DELAY);
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    skac_result_t result = bind_keypad_locked(id, generation);
    if (result == SKAC_OK)
        set_keypad_name_locked(id, generation, name);
    xSemaphoreGive(app.mutex);
    xSemaphoreGive(app.edits);
    return result == SKAC_OK ? ESP_OK : ESP_ERR_INVALID_STATE;
}

_Static_assert(SKAC_DENY_KEYPAD_SUSPENDED == 10, "SKAH history validates decisions up to 10");
static void used_key(uint32_t credential_id, char key[10])
{
    snprintf(key, 10, "u%08" PRIx32, credential_id);
}
// Single-use credentials: the consumption is written to NVS before any effect,
// so neither a quick second use nor a reboot can reuse the credential. The
// revision is kept, so in-flight actions of other accesses are not cancelled;
// the consumed counter makes a credential editor opened before it stale.
// Failure (edit in progress, NVS error) denies the access: fail-closed.
// Called by process() with app.mutex held.
// A suspended keypad: its identified events are recorded as keypad_suspended,
// nothing runs (not even KO/ALWAYS) and no single-use credential is consumed.
// Unknown, unverified and stale events keep their own denial.
static bool suspended_decision(bool suspended, skac_decision_t *decision)
{
    if (!suspended || !(*decision == SKAC_DECISION_ALLOW || *decision == SKAC_DENY_NO_RULE ||
                        skac_decision_known_denial(*decision)))
        return false;
    *decision = SKAC_DENY_KEYPAD_SUSPENDED;
    return true;
}
static void apply_consumption_markers(void)
{
    for (size_t i = 0; i < app.settings.core.policy.credential_count; i++) {
        skac_credential_t *credential = &app.settings.core.policy.credentials[i];
        if (!credential->single_use)
            continue;
        char key[10];
        uint32_t marker = 0;
        used_key(credential->id, key);
        const esp_err_t read = app.used ? nvs_get_u32(app.used, key, &marker) : ESP_FAIL;
        if (read != ESP_ERR_NVS_NOT_FOUND && (read != ESP_OK || marker >= app.profile_generation))
            credential->enabled = false;
    }
}
static bool consume_single_use_locked(skac_action_plan_t *plan)
{
    skac_credential_t *credential = NULL;
    for (size_t i = 0; i < app.settings.core.policy.credential_count; i++)
        if (app.settings.core.policy.credentials[i].id == plan->credential_id)
            credential = &app.settings.core.policy.credentials[i];
    if (!credential || !credential->single_use)
        return true;
    // Outputs paused (OTA), faulted or no durable profile: the access could not
    // run, so it is denied without spending the credential.
    if (app.updating || app.storage_error || app.executor.fault || !app.executor.armed)
        return false;
    if (!app.used || !app.edits || xSemaphoreTake(app.edits, 0) != pdTRUE)
        return false;
    char key[10];
    used_key(credential->id, key);
    const bool stored = nvs_set_u32(app.used, key, app.profile_generation) == ESP_OK &&
                        nvs_commit(app.used) == ESP_OK;
    if (stored) {
        credential->enabled = false;
        ++app.consumed;
    }
    xSemaphoreGive(app.edits);
    return stored;
}
static void process(input_t input)
{
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    const uint64_t received_at = now_ms();
    // Do not let delayed queue entries bind a keypad or reach policy evaluation.
    if (!access_event_is_fresh(input.seen, received_at)) {
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
        xSemaphoreGive(app.mutex);
        return;
    }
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
        // Pairing-generation changes invalidate old credentials and can make
        // queued MQTT publications stale. This lock is zero-wait: if a settings
        // edit or publisher owns it, drop the unbound event and keep local access
        // processing nonblocking. Taking app.edits with zero wait cannot invert
        // the normal edits-then-app.mutex order.
        if (!app.edits || xSemaphoreTake(app.edits, 0) != pdTRUE) {
            __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
            xSemaphoreGive(app.mutex);
            return;
        }
        if (bind_keypad_locked(input.keypad, input.generation) != SKAC_OK) {
            __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
            xSemaphoreGive(app.mutex);
            xSemaphoreGive(app.edits);
            return;
        }
        xSemaphoreGive(app.edits);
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
                 .monotonic_ms = input.seen,
                 .wall_time_available = input.wall_time_available,
                 .wall_time_ms = input.wall_time_ms},
        .assurance = SKAC_INTERNAL_LIMITED_NATIVE};
    // One profile plans a native event, so SKAC_RULE_ACTIONS entries hold
    // every plan (ADR-045).
    skac_planned_action_t plan_entries[SKAC_RULE_ACTIONS];
    skac_action_plan_t plan = {SKAC_PLAN_BUFFER(plan_entries)};
    skac_decision_t decision = skac_access_evaluate_native(&app.settings.core, &verified, &plan);
    if (input.revision != app.settings.revision) {
        decision = SKAC_DENY_STALE_EVENT;
        plan.count = 0;
    }
    if (suspended_decision(app.settings.devices[slot].suspended, &decision))
        plan.count = 0;
    bool failed = false;
    skac_action_outcome_t outcomes[SKAC_RULE_ACTIONS];
    skac_execution_report_t report = {SKAC_REPORT_BUFFER(outcomes)};
    // ALLOW and known-credential denials (KO/ALWAYS assignments) dispatch alike.
    const bool dispatch = decision == SKAC_DECISION_ALLOW || skac_decision_known_denial(decision);
    if (dispatch) {
        for (size_t i = 0; i < plan.count;) {
            const skac_action_t *action = &plan.actions[i].action;
            const bool disabled_output = action->kind != SKAC_ACTION_MQTT && action->kind != SKAC_ACTION_HTTP &&
                action->output_index < app.settings.hardware.output_count &&
                app.settings.hardware.outputs[action->output_index].disabled;
            if (disabled_output) {
                memmove(&plan.actions[i], &plan.actions[i + 1],
                        (plan.count - i - 1u) * sizeof(plan.actions[0]));
                --plan.count;
            } else {
                ++i;
            }
        }
    }
    if (decision == SKAC_DECISION_ALLOW && !consume_single_use_locked(&plan)) {
        decision = SKAC_DENY_STALE_EVENT;
        plan.count = 0;
    }
    if (dispatch && plan.count) {
        app.dispatch = (dispatch_context_t){
            .seen_ms = input.seen,
            .wall_time_ms = input.wall_time_ms,
            .keypad = input.keypad,
            .generation = input.generation,
            .credential_id = plan.default_access ? input.reference : plan.credential_id,
            .profile = plan.profile,
            .default_access = plan.default_access,
            .method = (uint8_t)input.method,
            .decision = (uint8_t)decision,
            .wall_time_available = input.wall_time_available,
            .manual_test = false,
        };
        failed = skac_executor_submit(&app.executor, &plan, now_ms(), &report) != SKAC_OK;
        if (!failed)
            for (size_t i = 0; i < report.count; i++)
                if (report.outcomes[i] == SKAC_ACTION_PROVIDER_FAILED ||
                    report.outcomes[i] == SKAC_ACTION_MQTT_DROPPED ||
                    report.outcomes[i] == SKAC_ACTION_HTTP_DROPPED ||
                    report.outcomes[i] == SKAC_ACTION_SKIPPED_FAULT)
                    failed = true;
    }
    size_t index = app.observed_count;
    for (size_t i = 0; i < app.observed_count; i++)
        if (app.observed[i].keypad == input.keypad &&
            app.observed[i].generation == input.generation &&
            app.observed[i].method == input.method &&
            app.observed[i].reference == input.reference) {
            index = i;
            break;
        }
    if(index==OBSERVED_MAX){index=0;for(size_t i=1;i<app.observed_count;i++)if(app.observed[i].seen<app.observed[index].seen)index=i;}
    if (index < OBSERVED_MAX) {
        app.observed[index] = (access_observed_t){.keypad = input.keypad, .sequence = app.sequence,
            .seen = input.seen, .generation = input.generation, .reference = input.reference,
            .method = input.method, .failed = failed};
        if (index == app.observed_count)
            ++app.observed_count;
    } else
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
    access_history_record_t record = {
        .boot_id = app.boot,
        .sequence = app.sequence,
        .keypad = input.keypad,
        .uptime_ms = input.seen,
        .generation = input.generation,
        .reference = input.reference,
        .method = (uint8_t)input.method,
        .decision = (uint8_t)decision,
        .action_count = (uint8_t)(plan.count > UINT8_MAX ? UINT8_MAX : plan.count),
        .failed = failed,
    };
    {
        for (size_t i = 0; i < app.settings.core.policy.credential_count; i++) {
            const skac_credential_t *credential = &app.settings.core.policy.credentials[i];
            if (credential->id == plan.credential_id &&
                credential->key.keypad == input.keypad &&
                credential->key.pairing_generation == input.generation &&
                credential->key.method == core_method(input.method) &&
                credential->key.device_reference == input.reference) {
                snprintf(record.label, sizeof(record.label), "%s", credential->label);
                break;
            }
        }
        // Default access (ADR-045): the credential has no entry, so the
        // record names it by method and reference (SKAH unchanged).
        if (plan.default_access)
            snprintf(record.label, sizeof(record.label), "%s %lu \xC2\xB7 Default access",
                     method_text(input.method), (unsigned long)input.reference);
    }
    record.action_ids_known=plan.count<=4;
    if(record.action_ids_known)for(size_t i=0;i<plan.count;i++){record.action_ids[i]=plan.actions[i].action.id;record.action_outcomes[i]=i<report.count?(uint8_t)report.outcomes[i]:0;}
    size_t action_text_used = 0;
    for (size_t i = 0; i < plan.count; i++)
        history_action_append(record.actions, sizeof(record.actions), &action_text_used,
                              &plan.actions[i].action);
    record.time_valid = input.wall_time_available;
    record.wall_time_ms = input.wall_time_ms;
    xSemaphoreGive(app.mutex);
    (void)access_history_record(&record);
}
static void worker(void *arg)
{
    (void)arg;
    input_t input;
    for (;;) {
        if (xQueueReceive(app.events, &input, pdMS_TO_TICKS(10)) == pdTRUE)
            process(input);
        xSemaphoreTake(app.mutex, portMAX_DELAY);
        const uint64_t current=now_ms();
        (void)skac_executor_tick(&app.executor,current);
        bool recover=false;
        const bool healthy=!app.executor.fault && !app.storage_error && !app.updating;
        if(!app.peripheral_fault && peripheral_manager_tick(&app.peripherals,current,healthy,&recover)!=SKAC_OK){
            app.peripheral_fault=true;
            (void)peripheral_manager_release(&app.peripherals);
        }
        const uint32_t revision=app.settings.revision;
        xSemaphoreGive(app.mutex);
        if(recover && (!recovery_event_ready || esp_event_post(SKAC_RECOVERY_EVENTS,1,&revision,sizeof(revision),0)!=ESP_OK))
            ESP_LOGW("access","Recovery AP request unavailable; release the button and retry");
    }
}
static void mqtt_track_network(bool *network, uint64_t *retry_ms)
{
    char ip[16];
    const bool available = wifi_get_sta_ip(ip, sizeof(ip));
    const uint64_t current = now_ms();
    if (*network != available) {
        *network = available;
        mqtt_set_network_available(available);
        *retry_ms = current + MQTT_START_RETRY_MS;
    } else if (available && current >= *retry_ms) {
        mqtt_retry_failed_start();
        *retry_ms = current + MQTT_START_RETRY_MS;
    }
}
static void mqtt_worker(void *arg)
{
    QueueHandle_t queue = arg;
    bool network = false;
    uint64_t retry_ms = 0;
    publication_t publication;
    for (;;) {
        mqtt_track_network(&network, &retry_ms);
        if (xQueueReceive(queue, &publication, pdMS_TO_TICKS(250)) == pdTRUE) {
            const uint64_t current = now_ms();
            // MQTT is an optional online output. Never retain a local backlog for reconnect.
            const bool online = network && mqtt_get_status() == MQTT_STATUS_UP;
            const bool valid = access_mqtt_publication_is_valid(
                publication.received_ms, current, publication.revision,
                __atomic_load_n(&app.ingress_revision, __ATOMIC_ACQUIRE), online);
            const bool submitted = valid && mqtt_publish_if_edits_idle(&publication) == 0;
            xSemaphoreTake(app.mutex, portMAX_DELAY);
            if (submitted) {
                count_up(&app.mqtt_submitted);
            } else {
                count_up(&app.mqtt_dropped);
            }
            if (app.mqtt_last_event.boot != publication.event.boot ||
                publication.event.sequence >= app.mqtt_last_event.sequence) {
                app.mqtt_last_event = publication.event;
                app.mqtt_last_outcome = submitted ? 2u : 3u;
            }
            xSemaphoreGive(app.mutex);
            if (!submitted)
                skac_console_emit(SKAC_DIAG_MQTT_DROPPED, current);
        }
    }
}
static void http_worker(void *arg)
{
    QueueHandle_t queue=arg;
    publication_t request;
    for(;;){
        xSemaphoreTake(app.mutex,portMAX_DELAY);
        if (!app.http_enabled && !uxQueueMessagesWaiting(queue)) {
            app.http_requests=NULL;
            xSemaphoreGive(app.mutex);
            vQueueDelete(queue);
            skac_resources_task_exit();
            vTaskDelete(NULL);
            return;
        }
        xSemaphoreGive(app.mutex);
        if(xQueueReceive(queue,&request,portMAX_DELAY)!=pdTRUE || !request.reference)continue;
        const uint64_t current=now_ms();
        bool submitted=false;
        access_action_info_t info={0};
        skac_action_t action={0};
        char credential[ACCESS_LABEL_SIZE]={0}, keypad[ACCESS_KEYPAD_NAME_SIZE]={0}, profile[SKAC_PROFILE_NAME_SIZE]={0};
        // Snapshot under app.mutex only: every commit replaces settings and
        // revision under this mutex, so revision equality identifies the
        // committed action. The MQTT edit gate is not needed here.
        if(access_http_request_is_valid(request.received_ms,current,request.revision,
             __atomic_load_n(&app.ingress_revision,__ATOMIC_ACQUIRE),true)){
            xSemaphoreTake(app.mutex,portMAX_DELAY);
            if(request.revision==app.settings.revision &&
               request.action_id){
                for(size_t index=0;index<app.settings.core.policy.action_count;index++){
                    if(app.settings.core.policy.actions[index].id!=request.action_id)continue;
                    action=app.settings.core.policy.actions[index];
                    info=app.settings.actions[index];
                    if(action.kind==SKAC_ACTION_HTTP)access_http_retain(&info);
                    submitted=action.kind==SKAC_ACTION_HTTP&&!action.disabled;
                    if(submitted)resolve_event_metadata_locked(&request,credential,keypad,profile);
                    break;
                }
            }
            xSemaphoreGive(app.mutex);
        }
        int status=-1;
        bool request_started=false;
        if(submitted){
            const char *stored_url=NULL,*stored_headers=NULL,*body=NULL;
            access_http_unpack(&info,&stored_url,&stored_headers,&body);
            const access_expand_context_t ctx = {
                .event = request.event,
                .credential = credential,
                .profile = profile,
                .keypad = keypad,
                .method = access_expand_method_text(core_method(request.method),
                                                    request.method == 4,
                                                    request.manual_test),
                .wall_time_ms = request.wall_time_ms,
                .wall_time_available = request.wall_time_available,
                .decision = (skac_decision_t)request.decision,
            };
            size_t expanded_headers_size=0;
            submitted = access_expand_headers(stored_headers, NULL, ACCESS_HTTP_HEADERS_MAX + 1u,
                                              &ctx, &expanded_headers_size) == ACCESS_EXPAND_OK;
            char empty_headers[1] = {0};
            char *expanded_headers = NULL;
            if (submitted && expanded_headers_size > 0) {
                expanded_headers = malloc(expanded_headers_size + 1u);
                if (!expanded_headers ||
                    access_expand_headers(stored_headers, expanded_headers,
                                          expanded_headers_size + 1u, &ctx, NULL) != ACCESS_EXPAND_OK)
                    submitted = false;
            }
            size_t expanded_size=0;
            submitted = submitted &&
                access_expand_body(body, (skac_escape_mode_t)action.escape_mode,
                                   NULL, ACCESS_HTTP_BODY_MAX + 1u, &ctx, &expanded_size) == ACCESS_EXPAND_OK;
            char *expanded = submitted ? malloc(expanded_size + 1u) : NULL;
            if (!expanded) submitted = false;
            if (submitted &&
                access_expand_body(body, (skac_escape_mode_t)action.escape_mode,
                                   expanded, expanded_size + 1u, &ctx, NULL) != ACCESS_EXPAND_OK)
                submitted = false;
            bool gated=false;
            if(submitted && !strncmp(stored_url,"https://",8)){
                // Wait for the shared TLS gate only within the start deadline,
                // then recheck everything below while holding it (ADR-041).
                const uint64_t waited_from=now_ms(),deadline=request.received_ms+ACCESS_HTTP_START_MAX_AGE_MS;
                gated=waited_from<deadline && access_tls_acquire((unsigned)(deadline-waited_from));
                submitted=gated;
            }
            if(submitted){
                const char *method=access_http_method(&info);
                // Recheck immediately before the network client owns the request,
                // after any gate wait. app.mutex is not held during DNS/TLS/I/O.
                xSemaphoreTake(app.mutex,portMAX_DELAY);
                submitted=access_http_request_is_valid(request.received_ms,now_ms(),
                    request.revision,__atomic_load_n(&app.ingress_revision,__ATOMIC_ACQUIRE),
                    wifi_station_session()==request.station_session) && !app.updating && !app.storage_error &&
                    !app.executor.fault && app.executor.armed;
                if(submitted){
                    count_up(&app.http_submitted);
                    request_started=true;
                    app.http_last_event=request.event;
                    app.http_last_action=request.action_id;
                    app.http_last_outcome=2;
                }
                xSemaphoreGive(app.mutex);
                if(submitted){
                    status=access_http_send(stored_url,method,
                        expanded_headers?expanded_headers:empty_headers,expanded,info.http.timeout_ms);
                }
            }
            if(gated)access_tls_release();
            free(expanded);
            free(expanded_headers);
        }
        if(action.kind==SKAC_ACTION_HTTP)access_http_release(&info);
        xSemaphoreTake(app.mutex,portMAX_DELAY);
        if(status>=100&&status<=599){
            if(status>=200&&status<300)count_up(&app.http_responses);
            else count_up(&app.http_failed);
        }
        else if(request_started)count_up(&app.http_failed);
        else count_up(&app.http_dropped);
        if(app.http_last_event.boot!=request.event.boot||
           request.event.sequence>=app.http_last_event.sequence){
            app.http_last_event=request.event;app.http_last_action=request.action_id;
            app.http_last_status=status;
            app.http_last_outcome=status>=200&&status<300?3:
                request_started?4:5;
        }
        xSemaphoreGive(app.mutex);
    }
}
// False while the saved time zone is unreadable or could not be applied:
// local time is then unknown, so events carry no usable wall time and
// scheduled credentials are denied as no_clock instead of using UTC.
static bool timezone_applied;
bool access_manager_set_timezone(const char *timezone)
{
    // TZ changes only here, under the mutex that serializes evaluation.
    // ESP-IDF's picolibc localtime_r re-parses TZ on every call with sscanf and
    // no allocation (checked in the linked call graph), so it never reads a
    // half-written TZ.
    if (app.mutex) xSemaphoreTake(app.mutex, portMAX_DELAY);
    const bool applied = timezone && setenv("TZ", timezone, 1) == 0;
    if (applied)
        tzset();
    __atomic_store_n(&timezone_applied, applied, __ATOMIC_RELEASE);
    if (app.mutex) xSemaphoreGive(app.mutex);
    return applied;
}
bool access_manager_timezone_applied(void) { return __atomic_load_n(&timezone_applied, __ATOMIC_ACQUIRE); }
esp_err_t access_manager_start(skac_target_t target)
{
    access_tls_gate_init();
    app.mutex = xSemaphoreCreateMutex();
    app.edits = xSemaphoreCreateMutex();
    app.events = xQueueCreate(EVENT_QUEUE_MAX, sizeof(input_t));
    if (!app.mutex || !app.edits || !app.events)
        return ESP_ERR_NO_MEM;
    access_settings_init(&app.settings, target);
    char timezone[WIFI_TIMEZONE_SIZE];
    // Never saved reads as UTC0; a read error or invalid rule leaves local time unknown.
    if (!access_manager_set_timezone(wifi_timezone_read(timezone, NULL) == ESP_OK ? timezone : NULL))
        ESP_LOGE("access", "saved time zone unusable: scheduled credentials are denied until it is set again");
    app.boot = ((uint64_t)esp_random() << 32) | esp_random();
    if (!app.boot)
        app.boot = 1;
    app.consumed = (uint32_t)app.boot;
    // access_settings_init established the empty, structurally valid policy.
    // Do not reinitialize its embedded core and erase hardware_generation.
    app.settings.core.boot_id = app.boot;
    skac_executor_init(&app.executor, app.boot);
    peripheral_manager_init(&app.peripherals);
    recovery_event_ready=esp_event_handler_register(SKAC_RECOVERY_EVENTS,1,recovery_event_handler,NULL)==ESP_OK;
    bool loaded = false;
    nvs_handle_t nvs;
    esp_err_t stored = nvs_open_from_partition("config", "access", NVS_READONLY, &nvs);
    if (stored == ESP_OK) {
        access_persist_manifest_t manifest = {0};
        bool manifest_present = false;
        if (!access_manifest_read(nvs, &manifest, &manifest_present)) {
            stored = ESP_FAIL;
        } else if (manifest_present) {
            // Startup has exclusive ownership. A failed decode is discarded below
            // before any GPIO configuration or worker can observe partial data.
            if (!access_persist_load(nvs, &manifest, target, &app.settings))
                stored = ESP_FAIL;
            else {
                loaded = true;
                stored = ESP_OK;
                app.profile_generation = manifest.generation;
                __atomic_store_n(&app.storage_bytes, manifest.size, __ATOMIC_RELEASE);
            }
        } else {
            stored = ESP_ERR_NVS_NOT_FOUND;
        }
        nvs_close(nvs);
    }
    app.storage_error = !loaded && stored != ESP_ERR_NVS_NOT_FOUND;
    // A consumption marker records the profile generation it was written
    // against. One at least as new as the loaded profile keeps its credential
    // disabled across a reboot; an older one was superseded by a later save,
    // which already holds the credential's state (including an explicit
    // re-enable). An unreadable marker counts as consumed. Without the marker
    // store, single-use credentials fail closed at consumption.
    if (nvs_open_from_partition("config", "skac_used", NVS_READWRITE, &app.used) != ESP_OK)
        app.used = 0;
    if (loaded)
        apply_consumption_markers();
    if (!loaded) {
        access_settings_release(&app.settings);
        access_settings_init(&app.settings, target);
    }
    if (apply_settings(&app.settings) != SKAC_OK) {
        access_settings_release(&app.settings);
        access_settings_init(&app.settings, target);
        app.storage_error = true;
        return ESP_FAIL;
    }
    if (xTaskCreate(worker, "local-access", 6144, NULL, 6, NULL) != pdPASS) {
        access_settings_release(&app.settings);
        return ESP_ERR_NO_MEM;
    }
    app.ready = true;
    xSemaphoreTake(app.mutex,portMAX_DELAY);
    start_http_if_configured_locked();
    xSemaphoreGive(app.mutex);
    skac_console_emit(SKAC_DIAG_FOUNDATION_READY, now_ms());
    return ESP_OK;
}

void access_manager_start_mqtt(void)
{
    if (!app.ready || !mqtt_init())
        return;

    QueueHandle_t queue = xQueueCreate(MQTT_QUEUE_MAX, sizeof(publication_t));
    if (!queue) {
        ESP_LOGW("access", "MQTT output queue unavailable for this boot");
        return;
    }
    if (xTaskCreate(mqtt_worker, "mqtt-output", 4096, queue, 3, NULL) != pdPASS) {
        vQueueDelete(queue);
        ESP_LOGW("access", "MQTT output worker unavailable for this boot");
        return;
    }
    // Local events may already be arriving. Publish the queue to the executor
    // only after its consumer exists, under the same lock used for dispatch.
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    app.publications = queue;
    xSemaphoreGive(app.mutex);
}

// Called at boot and after either configuration transaction commits, with app.mutex held.
static void start_http_if_configured_locked(void)
{
    app.http_enabled=false;
    for (size_t i=0; i<app.settings.core.policy.action_count; i++) {
        const skac_action_t *action=&app.settings.core.policy.actions[i];
        if (action->kind!=SKAC_ACTION_HTTP || action->disabled) continue;
        app.http_enabled=true;
        break;
    }
    if (app.http_requests) {
        if (!app.http_enabled) {
            // Wake an idle worker. A full queue is already waking it.
            const publication_t wake={0};
            (void)xQueueSend(app.http_requests,&wake,0);
        }
    } else if (app.http_enabled) {
        QueueHandle_t queue=xQueueCreate(HTTP_QUEUE_MAX,sizeof(publication_t));
        if (queue && xTaskCreate(http_worker,"http-actions",HTTP_WORKER_STACK_BYTES,queue,3,NULL)==pdPASS)
            app.http_requests=queue;
        else {
            if (queue) vQueueDelete(queue);
            ESP_LOGW("access","HTTP action worker unavailable");
        }
    }
}

void access_manager_event(const uint8_t mac[6], uint32_t generation, unsigned method,
                          uint32_t reference)
{
    if (!app.ready || !mac || !generation || method < 1 || method > 4)
        return;
    const uint64_t id = keypad_id(mac);
    int64_t wall_ms = 0;
    const bool wall_ok = capture_wall_time(&wall_ms) && access_manager_timezone_applied();
    input_t input = {.keypad = id,
                     .generation = generation,
                     .reference = reference,
                     .method = method,
                     .seen = now_ms(),
                     .wall_time_ms = wall_ms,
                     .wall_time_available = wall_ok,
                     .revision = __atomic_load_n(&app.ingress_revision, __ATOMIC_ACQUIRE)};
    if (xQueueSend(app.events, &input, 0) != pdTRUE)
        __atomic_fetch_add(&app.dropped, 1, __ATOMIC_RELAXED);
}
static void output_snapshot_locked(access_output_snapshot_t *snapshot)
{
    memset(snapshot,0,sizeof(*snapshot));snapshot->boot_id=app.boot;snapshot->sampled_ms=now_ms();
    snapshot->revision=app.settings.revision;snapshot->count=app.executor.config.output_count;
    snapshot->armed=app.executor.armed;snapshot->fault=app.executor.fault;snapshot->updating=app.updating;
    for(size_t i=0;i<snapshot->count;i++){
        const skac_output_t *config=&app.executor.config.outputs[i];
        memcpy(snapshot->outputs[i].name,config->name,sizeof(config->name));
        snapshot->outputs[i].gpio=config->gpio;snapshot->outputs[i].active_low=config->active_low;
        snapshot->outputs[i].disabled=config->disabled;snapshot->outputs[i].active=app.executor.outputs[i].active;
        snapshot->outputs[i].uncertain=app.executor.outputs[i].uncertain;
        snapshot->outputs[i].driven=(app.owned_pins&(UINT64_C(1)<<(unsigned)config->gpio))!=0;
        snapshot->outputs[i].pulse_deadline_ms=app.executor.outputs[i].pulse_deadline_ms;
    }
}
bool access_manager_output_snapshot(access_output_snapshot_t *out)
{
    if(!out || !app.mutex || !app.ready || xSemaphoreTake(app.mutex,pdMS_TO_TICKS(20))!=pdTRUE)return false;
    output_snapshot_locked(out);xSemaphoreGive(app.mutex);return true;
}
static bool status_printf(access_json_callback_t write, void *ctx, const char *format, ...)
{
    char text[320];
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return n > 0 && (size_t)n < sizeof(text) && write(text, (size_t)n, ctx);
}
bool access_manager_status_write(access_json_callback_t write, void *ctx)
{
    if (!app.ready || !app.mutex || !write)
        return false;
    struct {
        uint32_t revision, storage_bytes, consumed;
        bool http_enabled;
        uint64_t sequence, boot;
        uint32_t mqtt_queued, mqtt_submitted, mqtt_dropped;
        uint32_t http_queued,http_submitted,http_responses,http_failed,http_dropped;
        skac_event_id_t http_last_event;
        uint32_t http_last_action;
        int http_last_status;
        uint8_t http_last_outcome;
        skac_event_id_t mqtt_last_event;
        uint8_t mqtt_last_outcome;
        uint16_t credentials;
        uint8_t profiles, actions, outputs;
        size_t keypads;
        access_persist_budget_t budget;
        bool fault, storage_error, updating, peripheral_fault;
    } snapshot;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    snapshot.revision = app.settings.revision;
    snapshot.consumed = app.consumed;
    snapshot.storage_bytes = __atomic_load_n(&app.storage_bytes, __ATOMIC_ACQUIRE);
    snapshot.sequence = app.sequence;
    snapshot.boot = app.boot;
    snapshot.mqtt_queued = app.mqtt_queued;
    snapshot.mqtt_submitted = app.mqtt_submitted;
    snapshot.mqtt_dropped = app.mqtt_dropped;
    snapshot.mqtt_last_event = app.mqtt_last_event;
    snapshot.mqtt_last_outcome = app.mqtt_last_outcome;
    snapshot.http_enabled=app.http_enabled;
    snapshot.http_queued=app.http_queued;snapshot.http_submitted=app.http_submitted;
    snapshot.http_responses=app.http_responses;snapshot.http_failed=app.http_failed;
    snapshot.http_dropped=app.http_dropped;
    snapshot.http_last_event=app.http_last_event;snapshot.http_last_action=app.http_last_action;
    snapshot.http_last_status=app.http_last_status;snapshot.http_last_outcome=app.http_last_outcome;
    // Lock buttons have their own slots; capacity counts personal credentials.
    snapshot.credentials = 0;
    for (size_t i = 0; i < app.settings.core.policy.credential_count; i++)
        snapshot.credentials += app.settings.core.policy.credentials[i].key.method != SKAC_METHOD_NONE;
    snapshot.profiles = 0;
    for (size_t i = 0; i < SKAC_PROFILES; i++)
        snapshot.profiles += app.settings.core.policy.profiles[i].name[0] != 0;
    snapshot.actions = app.settings.core.policy.action_count;
    snapshot.outputs = app.settings.hardware.output_count;
    snapshot.keypads = app.settings.device_count;
    snapshot.budget = access_persist_budget(&app.settings);
    snapshot.fault = app.executor.fault;
    snapshot.storage_error = app.storage_error;
    snapshot.peripheral_fault=app.peripheral_fault;
    snapshot.updating = app.updating;
    access_output_snapshot_t output_state;
    output_snapshot_locked(&output_state);
    xSemaphoreGive(app.mutex);
    nvs_stats_t storage_stats = {0};
    const bool storage_stats_available = nvs_get_stats("config", &storage_stats) == ESP_OK;
    const unsigned free_heap = (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT);
    const unsigned largest_free = (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    const unsigned minimum_free = (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
    const char *mqtt_outcome = snapshot.mqtt_last_outcome == 1 ? "queued" :
                               snapshot.mqtt_last_outcome == 2 ? "submitted_unconfirmed" :
                               snapshot.mqtt_last_outcome == 3 ? "dropped" : "none";
    const char *http_outcome=snapshot.http_last_outcome==1?"queued":
        snapshot.http_last_outcome==2?"submitted":
        snapshot.http_last_outcome==3?"response":
        snapshot.http_last_outcome==4?"failed":
        snapshot.http_last_outcome==5?"dropped":"none";
#define B(v) ((v) ? "true" : "false")
    const bool ok =
        status_printf(write, ctx, "{\"revision\":%lu,\"consumed\":%lu,\"sequence\":%llu,\"boot_id\":\"%016llx\",\"fault\":%s,"
            "\"peripheral_fault\":%s,\"recovery_ready\":%s,\"storage_error\":%s,\"updating\":%s,\"storage_format\":\"%s\",",
            (unsigned long)snapshot.revision, (unsigned long)snapshot.consumed, (unsigned long long)snapshot.sequence, (unsigned long long)snapshot.boot,
            B(snapshot.fault), B(snapshot.peripheral_fault), B(recovery_event_ready), B(snapshot.storage_error),
            B(snapshot.updating), snapshot.storage_bytes ? "compact" : "none") &&
        status_printf(write, ctx, "\"storage_used_bytes\":%lu,\"compact_reserved_bytes\":%lu,\"compact_limit_bytes\":%lu,"
            "\"http_content_used_bytes\":%lu,\"http_content_limit_bytes\":%lu,\"storage_limit_bytes\":%lu,"
            "\"configuration_body_limit_bytes\":%lu,\"storage_stats_available\":%s,\"storage_free_entries\":%lu,"
            "\"storage_total_entries\":%lu,",
            (unsigned long)snapshot.storage_bytes, (unsigned long)snapshot.budget.reserved_bytes,
            (unsigned long)ACCESS_PERSIST_MAX, (unsigned long)snapshot.budget.http_content_bytes,
            (unsigned long)ACCESS_HTTP_PROFILE_CONTENT_MAX,
            (unsigned long)ACCESS_PERSIST_MAX,
            (unsigned long)ACCESS_HTTP_JSON_MAX, B(storage_stats_available),
            (unsigned long)(storage_stats_available ? storage_stats.free_entries : 0),
            (unsigned long)(storage_stats_available ? storage_stats.total_entries : 0)) &&
        status_printf(write, ctx, "\"free_heap\":%u,\"largest_free_block\":%u,\"minimum_free_heap\":%u,"
            "\"sizeof_access_settings\":%lu,\"sizeof_skac_access\":%lu,\"sizeof_action_plan\":%lu,\"sizeof_executor\":%lu,"
            "\"outputs\":",
            free_heap, largest_free, minimum_free, (unsigned long)sizeof(access_settings_t),
            (unsigned long)sizeof(skac_access_t),
            (unsigned long)(sizeof(skac_action_plan_t) + SKAC_RULE_ACTIONS * sizeof(skac_planned_action_t)), // native event plan
            (unsigned long)sizeof(skac_executor_t)) &&
        access_output_array_write(&output_state, output_state.sampled_ms, write, ctx) &&
        status_printf(write, ctx, ",\"uptime_ms\":%llu,\"mqtt_status\":\"%s\",\"armed\":%s,"
            "\"capacity\":{\"credentials\":%u,\"profiles\":%u,\"actions\":%u,\"outputs\":%u,\"keypads\":%u},"
            "\"usage\":{\"credentials\":%u,\"profiles\":%u,\"actions\":%u,\"outputs\":%u,\"keypads\":%u},",
            (unsigned long long)output_state.sampled_ms, mqtt_status_str(mqtt_get_status()), B(output_state.armed),
            (unsigned)SKAC_CREDENTIAL_CAPACITY, (unsigned)SKAC_PROFILES, (unsigned)SKAC_MAX_ACTIONS,
            (unsigned)SKAC_MAX_OUTPUTS, (unsigned)SKAC_MAX_KEYPADS,
            (unsigned)snapshot.credentials, (unsigned)snapshot.profiles, (unsigned)snapshot.actions,
            (unsigned)snapshot.outputs, (unsigned)snapshot.keypads) &&
        status_printf(write, ctx, "\"mqtt\":{\"queued\":%lu,\"submitted\":%lu,\"dropped\":%lu,"
            "\"last_event\":{\"boot_id\":\"%016llx\",\"sequence\":%llu,\"outcome\":\"%s\"}}",
            (unsigned long)snapshot.mqtt_queued, (unsigned long)snapshot.mqtt_submitted,
            (unsigned long)snapshot.mqtt_dropped, (unsigned long long)snapshot.mqtt_last_event.boot,
            (unsigned long long)snapshot.mqtt_last_event.sequence, mqtt_outcome);
#undef B
    if (!ok)
        return false;
    if (!snapshot.http_enabled && !snapshot.http_queued && !snapshot.http_dropped)
        return write("}", 1, ctx);
    return status_printf(write, ctx, ",\"http\":{\"queued\":%lu,\"submitted\":%lu,\"responses\":%lu,\"failed\":%lu,"
        "\"dropped\":%lu,\"last_action_id\":%lu,\"last_event_sequence\":%llu,\"last_status\":%d,\"last_outcome\":\"%s\"}}",
        (unsigned long)snapshot.http_queued, (unsigned long)snapshot.http_submitted,
        (unsigned long)snapshot.http_responses, (unsigned long)snapshot.http_failed,
        (unsigned long)snapshot.http_dropped, (unsigned long)snapshot.http_last_action,
        (unsigned long long)snapshot.http_last_event.sequence, snapshot.http_last_status, http_outcome);
}

uint32_t access_manager_consumed_locked(void) { return app.consumed; }

bool access_manager_read(bool (*reader)(const access_settings_t *settings, void *context), void *context)
{
    if (!app.ready || !reader || !app.mutex)
        return false;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    const bool ok = reader(&app.settings, context);
    xSemaphoreGive(app.mutex);
    return ok;
}

size_t access_manager_observed_count(void)
{
    if (!app.ready || !app.mutex)
        return 0;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    const size_t count = app.observed_count;
    xSemaphoreGive(app.mutex);
    return count;
}

bool access_manager_observed_at(size_t index, access_observed_t *out)
{
    if (!app.ready || !out || !app.mutex)
        return false;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    if (index >= app.observed_count) {
        xSemaphoreGive(app.mutex);
        return false;
    }
    *out = app.observed[index];
    xSemaphoreGive(app.mutex);
    return true;
}

static bool firmware_pending_verify(void);
static esp_err_t commit_candidate(access_settings_t *candidate, uint32_t expected,
                                  const cJSON *command, uint64_t forgotten,
                                  const char **error);
static esp_err_t prepare_restored_profile(access_settings_t *candidate, uint32_t revision,
                                          const skac_config_t *previous_hardware,
                                          const access_device_t *devices, size_t device_count,
                                          const char **error);

esp_err_t access_manager_restore_stream(access_persist_read_fn read, void *context, size_t size,
                                        uint32_t expected_revision, bool validate_only,
                                        const char **error)
{
    if (error)
        *error = "Backup restore is unavailable.";
    if (!error || !read || size < 10u || size > ACCESS_PERSIST_MAX || !app.ready)
        return ESP_ERR_INVALID_ARG;
    if (firmware_pending_verify()) {
        *error = "Firmware update startup check is in progress. Retry in a moment.";
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(app.edits, 0) != pdTRUE) {
        *error = "Another configuration change is being saved.";
        return ESP_ERR_INVALID_STATE;
    }
    access_settings_t *candidate = calloc(1, sizeof(*candidate));
    esp_err_t result = ESP_ERR_NO_MEM;
    if (!candidate) {
        *error="Not enough memory to check this backup. Close other clients and retry.";
        goto restore_done;
    }

    skac_config_t previous_hardware;
    access_device_t devices[SKAC_MAX_KEYPADS];
    size_t device_count;
    skac_target_t target;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    if (app.updating || app.settings.revision != expected_revision) {
        xSemaphoreGive(app.mutex);
        *error = app.updating ? "Firmware update in progress; outputs are paused."
                              : "Not saved: the configuration changed. Refresh and try again.";
        result = ESP_ERR_INVALID_STATE;
        goto restore_done;
    }
    previous_hardware = app.settings.hardware;
    device_count = app.settings.device_count;
    memcpy(devices, app.settings.devices, sizeof(devices));
    target = app.settings.hardware.target;
    xSemaphoreGive(app.mutex);

    if (!access_persist_decode_stream(size, target, read, context, candidate)) {
        *error = "Backup is corrupt or incompatible with this device.";
        result = ESP_ERR_INVALID_ARG;
        goto restore_done;
    }
    result = prepare_restored_profile(candidate, expected_revision, &previous_hardware,
                                      devices, device_count, error);
    if (result != ESP_OK)
        goto restore_done;
    if (!access_persist_admit(candidate, (access_persist_budget_t){0}, error)) {
        result = ESP_ERR_INVALID_SIZE;
        goto restore_done;
    }
    skac_hardware_policy_t policy = hardware_policy(candidate);
    skac_pin_error_t pin;
    if (!board_capable(candidate) ||
        skac_hardware_validate(&candidate->hardware, &policy, &pin) != SKAC_OK) {
        *error = "Backup GPIO settings are unavailable or conflicting on this module.";
        result = ESP_ERR_INVALID_ARG;
        goto restore_done;
    }
    if (validate_only) {
        xSemaphoreTake(app.mutex, portMAX_DELAY);
        const bool unchanged = app.settings.revision == expected_revision && !app.updating;
        xSemaphoreGive(app.mutex);
        result = unchanged ? ESP_OK : ESP_ERR_INVALID_STATE;
        if (!unchanged)
            *error = "Configuration changed while checking the backup. Retry.";
        goto restore_done;
    }
    result = commit_candidate(candidate, expected_revision, NULL, 0, error);
restore_done:
    access_settings_release(candidate);
    free(candidate);
    xSemaphoreGive(app.edits);
    return result;
}

// While a new image awaits confirmation, edits wait so that a rollback finds
// the profile the previous image saved. A stored profile this image cannot read
// (storage_error, e.g. after a format change, ADR-042) can only be replaced:
// edits are allowed, and the healthy state they restore confirms the image.
// Without them a reboot still rolls back to the previous image and profile.
static bool firmware_pending_verify(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY)
        return false;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    const bool unreadable = app.storage_error;
    xSemaphoreGive(app.mutex);
    return !unreadable;
}

// Caller holds the local mutex after successful persistence and activation.
static void settings_committed_locked(const cJSON *command, uint64_t forgotten)
{
    const cJSON *operation = cJSON_GetObjectItemCaseSensitive(command, "op");
    if ((cJSON_IsString(operation) && !strcmp(operation->valuestring, "reset")) ||
        (!command && !forgotten))
        app.observed_count = 0;
    if (forgotten) {
        clear_keypad_name_locked(forgotten);
        for (size_t i = 0; i < app.observed_count;)
            if (app.observed[i].keypad == forgotten) {
                memmove(&app.observed[i], &app.observed[i + 1],
                        (--app.observed_count - i) * sizeof(app.observed[0]));
            } else ++i;
    }
    if (cJSON_IsString(operation) && !strcmp(operation->valuestring, "delete_credential")) {
        uint64_t keypad = 0;
        uint32_t generation = 0, reference = 0;
        const cJSON *keypad_json = cJSON_GetObjectItemCaseSensitive(command, "keypad");
        const cJSON *generation_json = cJSON_GetObjectItemCaseSensitive(command, "generation");
        const cJSON *method_json = cJSON_GetObjectItemCaseSensitive(command, "method");
        const cJSON *reference_json = cJSON_GetObjectItemCaseSensitive(command, "reference");
        if (cJSON_IsString(keypad_json) && access_device_id(keypad_json->valuestring, &keypad) &&
            cJSON_IsNumber(generation_json) && cJSON_IsNumber(reference_json) &&
            cJSON_IsString(method_json)) {
            generation = (uint32_t)generation_json->valuedouble;
            reference = (uint32_t)reference_json->valuedouble;
            for (size_t i = 0; i < app.observed_count;)
                if (app.observed[i].keypad == keypad &&
                    app.observed[i].generation == generation &&
                    app.observed[i].reference == reference &&
                    !strcmp(method_text(app.observed[i].method), method_json->valuestring)) {
                    memmove(&app.observed[i], &app.observed[i + 1],
                            (--app.observed_count - i) * sizeof(app.observed[0]));
                } else ++i;
        }
    }
    app.storage_error = false;
    start_http_if_configured_locked();
    skac_console_emit(SKAC_DIAG_CONFIG_SAVED, now_ms());
}

// Explicit binary restore retains its private candidate; routine edits use the
// compact transaction below, sharing the same NVS bank transaction.
static esp_err_t commit_candidate(access_settings_t *candidate, uint32_t expected,
                                  const cJSON *command, uint64_t forgotten,
                                  const char **error)
{
    skac_hardware_policy_t hardware = hardware_policy(candidate);
    skac_pin_error_t pin;
    if (access_settings_validate(candidate) != SKAC_OK || !board_capable(candidate) ||
        skac_hardware_validate(&candidate->hardware, &hardware, &pin) != SKAC_OK) {
        *error = "GPIO is reserved, unavailable or conflicting. Check your module wiring.";
        return ESP_ERR_INVALID_ARG;
    }
    size_t counted = 0, encoded = 0;
    if (!access_persist_encode_stream(candidate, access_persist_count, &counted, &encoded)) {
        *error = "Access profile exceeds its 24 KiB storage budget.";
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t *chunk = malloc(ACCESS_PERSIST_CHUNK_SIZE);
    if (!chunk) {
        *error = "Not enough memory to save configuration. Close other clients and retry.";
        return ESP_ERR_NO_MEM;
    }
    esp_err_t result = persist_profile(candidate, NULL, chunk);
    if (result != ESP_OK) {
        free(chunk);
        *error = result == ESP_ERR_NVS_NOT_ENOUGH_SPACE
            ? "Not enough NVS storage space to save configuration. Shorten or remove saved HTTP request details or clear history."
            : "Could not save configuration. No new settings were activated.";
        return result;
    }
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    if (app.settings.revision != expected || app.updating) {
        result = ESP_ERR_INVALID_STATE;
        *error = "Not saved: the configuration changed during save. Refresh and try again.";
    } else if (apply_settings(candidate) != SKAC_OK) {
        result = ESP_FAIL;
        *error = "Output initialization failed; check wiring and device fault status.";
    } else {
        settings_committed_locked(command, forgotten);
        result = ESP_OK;
    }
    if (result != ESP_OK) {
        access_settings_release(candidate);
        access_settings_clone(candidate, &app.settings);
    }
    xSemaphoreGive(app.mutex);
    if (result != ESP_OK && persist_profile(candidate, NULL, chunk) != ESP_OK) {
        xSemaphoreTake(app.mutex, portMAX_DELAY);
        app.storage_error = true;
        xSemaphoreGive(app.mutex);
        *error = "Settings rollback could not be saved; inspect storage before rebooting.";
    }
    free(chunk);
    return result;
}

static esp_err_t prepare_restored_profile(access_settings_t *candidate, uint32_t revision,
                                          const skac_config_t *previous_hardware,
                                          const access_device_t *devices, size_t device_count,
                                          const char **error)
{
    if (candidate->hardware.target != previous_hardware->target ||
        candidate->device_count != device_count) {
        *error = "This backup targets a different chip or keypad set.";
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < device_count; i++) {
        bool matched = false;
        for (size_t j = 0; j < candidate->device_count; j++)
            if (candidate->devices[j].id == devices[i].id &&
                candidate->devices[j].generation == devices[i].generation)
                matched = true;
        if (!matched) {
            *error = "This backup contains a keypad pairing that is no longer active.";
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (revision >= UINT32_MAX - 1u || previous_hardware->generation >= UINT32_MAX) {
        *error = "Configuration generation limit reached.";
        return ESP_ERR_INVALID_STATE;
    }
    access_settings_redact_http(candidate);
    access_settings_revalidate_wiring(candidate,previous_hardware);
    candidate->revision = revision + 1u;
    candidate->hardware.generation = previous_hardware->generation + 1u;
    candidate->core.policy.hardware_generation = candidate->hardware.generation;
    if (access_settings_validate(candidate) != SKAC_OK) {
        *error = "Backup configuration failed validation.";
        return ESP_ERR_INVALID_ARG;
    }
    if (access_settings_invalid_template(candidate) < SKAC_MAX_ACTIONS) {
        *error = "Backup contains an enabled action whose HTTP headers, HTTP body or MQTT payload template is invalid or too long when expanded.";
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

static esp_err_t change_settings(const cJSON *command, const char **error, uint64_t forgotten)
{
    *error = "Access configuration unavailable";
    if (!app.ready)
        return ESP_ERR_INVALID_STATE;
    if (firmware_pending_verify()) {
        *error = "Firmware update startup check is in progress. Retry in a moment.";
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(app.edits, 0) != pdTRUE) {
        *error = "Another configuration change is being saved";
        return ESP_ERR_INVALID_STATE;
    }
    access_snapshot_t before = {0}, after = {0};
    uint8_t *chunk = NULL;
    // The codec excludes all runtime core fields. Preserve the complete prefix,
    // including admission high-water and per-keypad bindings, across previews
    // and activation. Executor/ingress ownership is untouched by the preview.
    uint8_t runtime[offsetof(skac_access_t, policy)];
    esp_err_t result = ESP_ERR_INVALID_STATE;
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    if(app.updating){xSemaphoreGive(app.mutex);*error="Firmware update in progress; outputs are paused";goto done;}
    const uint32_t expected = app.settings.revision;
    const skac_target_t target = app.settings.hardware.target;
    const cJSON *revision = cJSON_GetObjectItemCaseSensitive(command, "revision");
    const cJSON *operation = cJSON_GetObjectItemCaseSensitive(command, "op");
    // A credential editor carries "enabled"; one opened before a single-use
    // consumption must not silently re-enable the consumed credential.
    const cJSON *consumed = cJSON_GetObjectItemCaseSensitive(command, "consumed");
    const bool credential_edit = cJSON_IsString(operation) && !strcmp(operation->valuestring, "credential");
    if (!forgotten && (!cJSON_IsNumber(revision) || revision->valuedouble != expected ||
                       (credential_edit && (!cJSON_IsNumber(consumed) || consumed->valuedouble != app.consumed)))) {
        xSemaphoreGive(app.mutex);
        *error = "Not saved: the configuration changed. Refresh and try again.";
        goto done;
    }
    const bool restore = cJSON_IsString(operation) && !strcmp(operation->valuestring, "restore");
    const access_persist_budget_t previous = access_persist_budget(&app.settings);
    // Two compact images can cost more than one complete candidate for a dense
    // profile. Retain the old representation when it fits, using last durable
    // size only as an allocation heuristic (never as a validation decision).
    // Fragmented heaps still fall through to small independent allocations.
    const uint32_t stored_size = __atomic_load_n(&app.storage_bytes, __ATOMIC_ACQUIRE);
    // Skip the contiguous attempt when the heap cannot hold it, so ordinary
    // fragmentation is not reported as an allocation failure (ADR-040 S0).
    if ((restore || stored_size >= sizeof(access_settings_t) / 2u) &&
        heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= sizeof(access_settings_t)) {
        access_settings_t *candidate = malloc(sizeof(*candidate));
        if (candidate) {
            access_settings_clone(candidate, &app.settings);
            xSemaphoreGive(app.mutex);
            if ((forgotten ? access_settings_forget(candidate, forgotten)
                 : restore ? access_settings_restore_edit(candidate, command, error)
                           : access_settings_edit(candidate, command, error)) != SKAC_OK)
                result = ESP_ERR_INVALID_ARG;
            else if (!access_persist_admit(candidate, previous, error))
                result = ESP_ERR_INVALID_SIZE;
            else
                result = commit_candidate(candidate, expected, command, forgotten, error);
            access_settings_release(candidate);
            free(candidate);
            goto done;
        }
    }
    if (!access_snapshot_capture(&before, &app.settings)) {
        xSemaphoreGive(app.mutex);
        *error = "Not enough memory to prepare configuration. Close other clients and retry.";
        result = ESP_ERR_NO_MEM;
        goto done;
    }
    memcpy(runtime, &app.settings.core, sizeof(runtime));
    // Bounded reversible preview: no drivers, network or flash are called while
    // the live object is borrowed. Restore uses only the private valid image;
    // it cannot allocate even after capture of the postimage runs out of heap.
    if ((forgotten ? access_settings_forget(&app.settings, forgotten)
         : restore ? access_settings_restore_edit(&app.settings, command, error)
                   : access_settings_edit(&app.settings, command, error)) != SKAC_OK) {
        result = ESP_ERR_INVALID_ARG;
    } else if (!access_persist_admit(&app.settings, previous, error)) {
        result = ESP_ERR_INVALID_SIZE;
    } else {
        skac_hardware_policy_t hardware = hardware_policy(&app.settings);
        if (!board_capable(&app.settings) ||
            skac_hardware_validate(&app.settings.hardware, &hardware, NULL) != SKAC_OK) {
            *error = "GPIO is reserved, unavailable or conflicting. Check your module wiring.";
            result = ESP_ERR_INVALID_ARG;
        } else {
            size_t counted = 0, encoded = 0;
            if (!access_persist_encode_stream(&app.settings, access_persist_count, &counted, &encoded)) {
                *error = "Access profile exceeds its 24 KiB storage budget.";
                result = ESP_ERR_INVALID_SIZE;
            } else if (!access_snapshot_capture(&after, &app.settings)) {
                *error = "Not enough memory to prepare configuration. Close other clients and retry.";
                result = ESP_ERR_NO_MEM;
            } else {
                result = ESP_OK;
            }
        }
    }
    // Captured images are private and deterministic. Failure here is an
    // internal invariant violation: never release a partial policy to access.
    if (!access_snapshot_restore(&before, target, &app.settings))
        abort();
    memcpy(&app.settings.core, runtime, sizeof(runtime));
    xSemaphoreGive(app.mutex);
    if (result != ESP_OK)
        goto done;

    chunk = malloc(ACCESS_PERSIST_CHUNK_SIZE);
    if (!chunk) {
        *error = "Not enough memory to save configuration. Close other clients and retry.";
        result = ESP_ERR_NO_MEM;
        goto done;
    }
    result = persist_profile(NULL, &after, chunk);
    if (result != ESP_OK) {
        *error = result == ESP_ERR_NVS_NOT_ENOUGH_SPACE
            ? "Not enough NVS storage space to save configuration. Shorten or remove saved HTTP request details or clear history."
            : "Could not save configuration. No new settings were activated.";
        goto done;
    }
    xSemaphoreTake(app.mutex, portMAX_DELAY);
    // app.edits excludes binding/configuration changes during NVS work. Local
    // events and output deadline ticks continued using the restored old policy.
    if (app.settings.revision != expected || app.updating) {
        result = ESP_ERR_INVALID_STATE;
        *error = "Not saved: the configuration changed during save. Refresh and try again.";
    } else {
        memcpy(runtime, &app.settings.core, sizeof(runtime));
        if (!access_snapshot_restore(&after, target, &app.settings))
            abort();
        memcpy(&app.settings.core, runtime, sizeof(runtime));
        if (apply_settings(&app.settings) == SKAC_OK) {
            settings_committed_locked(command, forgotten);
            result = ESP_OK;
        } else {
            if (!access_snapshot_restore(&before, target, &app.settings))
                abort();
            memcpy(&app.settings.core, runtime, sizeof(runtime));
            result = ESP_FAIL;
            *error = "Output initialization failed; check wiring and device fault status.";
        }
    }
    xSemaphoreGive(app.mutex);
    if (result != ESP_OK && persist_profile(NULL, &before, chunk) != ESP_OK) {
        xSemaphoreTake(app.mutex, portMAX_DELAY);
        app.storage_error = true;
        xSemaphoreGive(app.mutex);
        *error = "Settings rollback could not be saved; inspect storage before rebooting.";
    }
done:
    free(chunk);
    access_snapshot_free(&before);
    access_snapshot_free(&after);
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
    const uint64_t id = keypad_id(mac);
    if (!id) return ESP_ERR_INVALID_ARG;
    const char *error = NULL;
    const esp_err_t result = change_settings(NULL, &error, id);
    return result == ESP_OK ? access_history_clear(id) : result;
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
    access_settings_clone(snapshot, &app.settings);
    xSemaphoreGive(app.mutex);
    cJSON *json = access_settings_export(snapshot);
    access_settings_release(snapshot);
    free(snapshot);
    return json;
}

bool access_manager_healthy(void)
{
    if(!app.ready)return false;
    xSemaphoreTake(app.mutex,portMAX_DELAY);const bool healthy=!app.storage_error&&!app.executor.fault;xSemaphoreGive(app.mutex);return healthy;
}
