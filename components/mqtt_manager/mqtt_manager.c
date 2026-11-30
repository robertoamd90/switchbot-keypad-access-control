// SPDX-License-Identifier: GPL-3.0-only
// Adapted from BBB bf5822b2f4822e2722da7d9a2818482e5dfdd87b; THIRD_PARTY_NOTICES.md.
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include <stdatomic.h>
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/portmacro.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "esp_log.h"
#include "mbedtls/platform_util.h"
#include "esp_crt_bundle.h"
#include "mqtt_manager.h"

#define MQTT_MAX_SUBS 8
#define MQTT_MAX_TOPIC_LEN 128
#define MQTT_MAX_PAYLOAD 1024

static const char *TAG = "mqtt_manager";

typedef struct {
    char topic[MQTT_MAX_TOPIC_LEN];
    mqtt_message_cb_t cb;
} mqtt_sub_t;

static esp_mqtt_client_handle_t s_client = NULL;
static _Atomic mqtt_status_t s_status = MQTT_STATUS_NOT_CONFIG;
static bool s_stopping = false;
static bool s_network_available = false;
static mqtt_sub_t s_subs[MQTT_MAX_SUBS];
static int s_nsubs = 0;
static mqtt_status_cb_t s_status_cb = NULL;
static SemaphoreHandle_t s_op_mutex = NULL;
static SemaphoreHandle_t s_subs_mutex = NULL;
static StaticSemaphore_t s_op_mutex_buf;
static StaticSemaphore_t s_subs_mutex_buf;
static portMUX_TYPE s_init_lock = portMUX_INITIALIZER_UNLOCKED;

static bool ensure_runtime_state(void)
{
    if (s_op_mutex && s_subs_mutex)
        return true;

    portENTER_CRITICAL(&s_init_lock);
    if (!s_op_mutex) {
        s_op_mutex = xSemaphoreCreateMutexStatic(&s_op_mutex_buf);
    }
    if (!s_subs_mutex) {
        s_subs_mutex = xSemaphoreCreateMutexStatic(&s_subs_mutex_buf);
    }
    portEXIT_CRITICAL(&s_init_lock);
    return s_op_mutex != NULL && s_subs_mutex != NULL;
}

static bool load_saved_password(char *pass, size_t pass_len)
{
    nvs_handle_t nvs;
    if (!pass || pass_len == 0)
        return false;
    if (nvs_open("mqtt", NVS_READONLY, &nvs) != ESP_OK)
        return false;

    pass[0] = '\0';
    bool ok = (nvs_get_str(nvs, "pass", pass, &pass_len) == ESP_OK && strlen(pass) > 0);
    nvs_close(nvs);
    return ok;
}

static void set_status(mqtt_status_t status)
{
    if (s_status == status)
        return;
    s_status = status;
    if (s_status_cb) {
        s_status_cb(status);
    }
}

static mqtt_status_t mqtt_error_status(void)
{
    return s_network_available ? MQTT_STATUS_ERROR : MQTT_STATUS_WAITING_NET;
}

// ── Event handler ──────────────────────────────────────────────────────────────

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t ev = event_data;

    if (s_stopping)
        return;

    switch (event_id) {
    case MQTT_EVENT_CONNECTED:
        set_status(MQTT_STATUS_UP);
        ESP_LOGI(TAG, "connected to broker");
        // Safe without s_op_mutex: destroy_client() blocks until the MQTT
        // task exits, so s_client cannot be freed while this callback runs.
        xSemaphoreTake(s_subs_mutex, portMAX_DELAY);
        for (int i = 0; i < s_nsubs; i++) {
            esp_mqtt_client_subscribe(s_client, s_subs[i].topic, 1);
        }
        xSemaphoreGive(s_subs_mutex);
        break;

    case MQTT_EVENT_DISCONNECTED:
        if (!s_network_available) {
            set_status(MQTT_STATUS_WAITING_NET);
        } else if (s_status != MQTT_STATUS_ERROR) {
            set_status(MQTT_STATUS_CONNECTING);
        }
        ESP_LOGW(TAG, "disconnected from broker");
        break;

    case MQTT_EVENT_DATA:
        if (ev->topic_len > MQTT_MAX_TOPIC_LEN || ev->data_len > MQTT_MAX_PAYLOAD) {
            ESP_LOGW(TAG, "message too large, skipped");
            break;
        }
        if (ev->topic_len > 0) {
            char payload[MQTT_MAX_PAYLOAD + 1];
            if (ev->data_len > 0) {
                memcpy(payload, ev->data, ev->data_len);
            }
            payload[ev->data_len] = '\0';

            char topic[MQTT_MAX_TOPIC_LEN + 1];
            memcpy(topic, ev->topic, ev->topic_len);
            topic[ev->topic_len] = '\0';

            mqtt_message_cb_t cb = NULL;
            xSemaphoreTake(s_subs_mutex, portMAX_DELAY);
            for (int i = 0; i < s_nsubs; i++) {
                if (strcmp(s_subs[i].topic, topic) == 0) {
                    cb = s_subs[i].cb;
                    break;
                }
            }
            xSemaphoreGive(s_subs_mutex);
            if (cb)
                cb(topic, payload, ev->data_len);
        }
        break;

    case MQTT_EVENT_ERROR:
        set_status(mqtt_error_status());
        ESP_LOGE(TAG, "MQTT error");
        break;

    default:
        break;
    }
}

// ── Helpers ─────────────────────────────────────────────────────────────────────

static void destroy_client(void)
{
    if (s_client) {
        s_stopping = true;
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
        s_stopping = false;
    }
}

static bool load_credentials(char *host, size_t host_len, char *port_str, size_t port_len,
                             char *user, size_t user_len, char *pass, size_t pass_len,
                             bool *use_tls)
{
    nvs_handle_t nvs;
    if (nvs_open("mqtt", NVS_READONLY, &nvs) != ESP_OK)
        return false;

    char tls_str[4] = {};
    size_t tls_len = sizeof(tls_str);

    host[0] = '\0';
    port_str[0] = '\0';
    user[0] = '\0';
    pass[0] = '\0';
    if (use_tls)
        *use_tls = false;

    bool ok = (nvs_get_str(nvs, "host", host, &host_len) == ESP_OK &&
               nvs_get_str(nvs, "port", port_str, &port_len) == ESP_OK && strlen(host) > 0 &&
               strlen(port_str) > 0);

    if (ok) {
        nvs_get_str(nvs, "user", user, &user_len);
        nvs_get_str(nvs, "pass", pass, &pass_len);
    }

    if (ok && use_tls && nvs_get_str(nvs, "tls", tls_str, &tls_len) == ESP_OK) {
        *use_tls = (tls_str[0] == '1');
    }

    nvs_close(nvs);
    return ok;
}

static bool load_saved_config(char *host, size_t host_len, uint32_t *port, char *user,
                              size_t user_len, char *pass, size_t pass_len, bool *use_tls)
{
    char port_str[8] = {};
    if (!load_credentials(host, host_len, port_str, sizeof(port_str), user, user_len, pass,
                          pass_len, use_tls)) {
        return false;
    }
    if (port)
        *port = (uint32_t)atoi(port_str);
    return true;
}

static esp_err_t snapshot_saved_config_locked(char *host, size_t host_len, char *port_str,
                                              size_t port_len, char *user, size_t user_len,
                                              char *pass, size_t pass_len, char *tls_str,
                                              size_t tls_len)
{
    if (host_len > 0)
        host[0] = '\0';
    if (port_len > 0)
        port_str[0] = '\0';
    if (user_len > 0)
        user[0] = '\0';
    if (pass_len > 0)
        pass[0] = '\0';
    if (tls_len > 0)
        tls_str[0] = '\0';

    nvs_handle_t nvs;
    esp_err_t err = nvs_open("mqtt", NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return ESP_OK;
    if (err != ESP_OK)
        return err;

    err = nvs_get_str(nvs, "host", host, &host_len);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        err = ESP_OK;
    if (err == ESP_OK) {
        err = nvs_get_str(nvs, "port", port_str, &port_len);
        if (err == ESP_ERR_NVS_NOT_FOUND)
            err = ESP_OK;
    }
    if (err == ESP_OK) {
        err = nvs_get_str(nvs, "user", user, &user_len);
        if (err == ESP_ERR_NVS_NOT_FOUND)
            err = ESP_OK;
    }
    if (err == ESP_OK) {
        err = nvs_get_str(nvs, "pass", pass, &pass_len);
        if (err == ESP_ERR_NVS_NOT_FOUND)
            err = ESP_OK;
    }
    if (err == ESP_OK) {
        err = nvs_get_str(nvs, "tls", tls_str, &tls_len);
        if (err == ESP_ERR_NVS_NOT_FOUND)
            err = ESP_OK;
    }

    nvs_close(nvs);
    return err;
}

// ── Public API ────────────────────────────────────────────────────────────────

static void mqtt_connect_broker_locked(const char *host, uint32_t port, const char *username,
                                       const char *password, bool use_tls)
{
    destroy_client();

    esp_mqtt_client_config_t cfg = {
        .broker.address.hostname = host,
        .broker.address.port = port,
        .broker.address.transport = use_tls ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP,
        .broker.verification.crt_bundle_attach = use_tls ? esp_crt_bundle_attach : NULL,
        .broker.verification.skip_cert_common_name_check = false,
        .credentials.username = username,
        .credentials.authentication.password = password,
        .session.keepalive = 15,
        .network.reconnect_timeout_ms = 2000,
        .network.timeout_ms = 5000,
    };

    set_status(MQTT_STATUS_CONNECTING);
    s_client = esp_mqtt_client_init(&cfg);
    if (!s_client) {
        set_status(mqtt_error_status());
        ESP_LOGE(TAG, "client init failed");
        destroy_client();
        return;
    }
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    if (esp_mqtt_client_start(s_client) != ESP_OK) {
        set_status(mqtt_error_status());
        ESP_LOGE(TAG, "client start failed");
        destroy_client();
        return;
    }
}

void mqtt_connect_broker(const char *host, uint32_t port, const char *username,
                         const char *password, bool use_tls)
{
    if (!ensure_runtime_state()) {
        set_status(mqtt_error_status());
        ESP_LOGE(TAG, "runtime init failed");
        return;
    }

    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    mqtt_connect_broker_locked(host, port, username, password, use_tls);
    xSemaphoreGive(s_op_mutex);
}

struct cJSON *mqtt_config_export(mqtt_export_view_t view)
{
    if (!ensure_runtime_state())
        return NULL;

    cJSON *mqtt = cJSON_CreateObject();
    if (!mqtt)
        return NULL;

    char host[128] = {0};
    char user[64] = {0};
    char pass[64] = {0};
    char port_str[8] = {0};
    char tls_str[4] = {0};
    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    err = snapshot_saved_config_locked(host, sizeof(host), port_str, sizeof(port_str), user,
                                       sizeof(user), pass, sizeof(pass), tls_str, sizeof(tls_str));
    xSemaphoreGive(s_op_mutex);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "could not snapshot MQTT config for export: %s", esp_err_to_name(err));
        cJSON_Delete(mqtt);
        return NULL;
    }

    const bool configured = host[0] != '\0';
    const int port = (port_str[0] != '\0') ? atoi(port_str) : 1883;
    const bool use_tls = strcmp(tls_str, "1") == 0;

    (void)view;
    cJSON_AddBoolToObject(mqtt, "enabled", configured && s_status != MQTT_STATUS_DISABLED);
    cJSON_AddBoolToObject(mqtt, "configured", configured);
    cJSON_AddStringToObject(mqtt, "host", host);
    cJSON_AddNumberToObject(mqtt, "port", port);
    cJSON_AddStringToObject(mqtt, "username", user);
    cJSON_AddBoolToObject(mqtt, "tls", use_tls);
    cJSON_AddBoolToObject(mqtt, "password_set", pass[0] != '\0');
    mbedtls_platform_zeroize(pass, sizeof(pass));
    return mqtt;
}

bool mqtt_init(void)
{
    nvs_handle_t settings;
    uint8_t enabled = 1;
    if (nvs_open("mqtt", NVS_READONLY, &settings) == ESP_OK) {
        nvs_get_u8(settings, "enabled", &enabled);
        nvs_close(settings);
    }
    if (!enabled) {
        set_status(MQTT_STATUS_DISABLED);
        return true;
    }
    if (!ensure_runtime_state()) {
        set_status(MQTT_STATUS_ERROR);
        ESP_LOGE(TAG, "runtime init failed");
        return false;
    }

    char host[128] = {0}, port_str[8] = {0}, user[64] = {0}, pass[64] = {0};
    bool use_tls = false;
    if (load_credentials(host, sizeof(host), port_str, sizeof(port_str), user, sizeof(user), pass,
                         sizeof(pass), &use_tls)) {
        set_status(MQTT_STATUS_WAITING_NET);
    } else {
        set_status(MQTT_STATUS_NOT_CONFIG);
    }
    return true;
}

static bool saved_enabled(void)
{
    nvs_handle_t settings;
    uint8_t enabled = 1;
    if (nvs_open("mqtt", NVS_READONLY, &settings) == ESP_OK) {
        nvs_get_u8(settings, "enabled", &enabled);
        nvs_close(settings);
    }
    return enabled != 0;
}

// Decides under s_op_mutex so a concurrent disable or broker change cannot be
// overwritten by a stale status or settings snapshot.
static void network_changed_locked(bool available)
{
    s_network_available = available;
    if (s_status == MQTT_STATUS_DISABLED)
        return;

    char host[128] = {}, user[64] = {}, pass[64] = {};
    uint32_t port = 0;
    bool use_tls = false;
    if (!available) {
        set_status(load_saved_config(host, sizeof(host), &port, user, sizeof(user), pass,
                                     sizeof(pass), &use_tls)
                       ? MQTT_STATUS_WAITING_NET
                       : MQTT_STATUS_NOT_CONFIG);
    } else if (s_client) {
        if (s_status != MQTT_STATUS_UP)
            set_status(MQTT_STATUS_CONNECTING);
    } else if (!saved_enabled()) {
        set_status(MQTT_STATUS_DISABLED);
    } else if (!load_saved_config(host, sizeof(host), &port, user, sizeof(user), pass,
                                  sizeof(pass), &use_tls)) {
        set_status(MQTT_STATUS_NOT_CONFIG);
    } else {
        ESP_LOGI(TAG, "connecting to %s:%" PRIu32 "%s", host, port, use_tls ? " (TLS)" : "");
        mqtt_connect_broker_locked(host, port, user, pass, use_tls);
    }
    mbedtls_platform_zeroize(pass, sizeof(pass));
}

void mqtt_set_network_available(bool available)
{
    if (!ensure_runtime_state()) {
        set_status(available ? MQTT_STATUS_ERROR : MQTT_STATUS_WAITING_NET);
        ESP_LOGE(TAG, "runtime init failed");
        return;
    }
    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    network_changed_locked(available);
    xSemaphoreGive(s_op_mutex);
}

void mqtt_retry_failed_start(void)
{
    if (!ensure_runtime_state())
        return;
    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    // An existing client reconnects by itself; only a failed init/start has no retry.
    if (s_network_available && !s_client && s_status == MQTT_STATUS_ERROR)
        network_changed_locked(true);
    xSemaphoreGive(s_op_mutex);
}

esp_err_t mqtt_configure_api(const char *host, uint32_t port, const char *username,
                           const char *password, bool use_tls, bool password_provided, bool enabled)
{
    if (!host || !username || !password || strlen(host)>=128 || strlen(username)>=64 ||
        strlen(password)>=64 || !port || port>65535 || (enabled && !host[0]) || strstr(host,"://"))
        return ESP_ERR_INVALID_ARG;
    if (!ensure_runtime_state())
        return ESP_ERR_NO_MEM;
    char pass[64] = {0}, port_string[8];
    snprintf(port_string, sizeof(port_string), "%" PRIu32, port);
    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    if (password_provided)
        strlcpy(pass, password, sizeof(pass));
    else
        load_saved_password(pass, sizeof(pass));
    nvs_handle_t nvs;
    esp_err_t result = nvs_open("mqtt", NVS_READWRITE, &nvs);
    if (result == ESP_OK) {
        result = nvs_set_str(nvs, "host", host);
        if (result == ESP_OK)
            result = nvs_set_str(nvs, "port", port_string);
        if (result == ESP_OK)
            result = nvs_set_str(nvs, "user", username);
        if (result == ESP_OK)
            result = nvs_set_str(nvs, "pass", pass);
        if (result == ESP_OK)
            result = nvs_set_str(nvs, "tls", use_tls ? "1" : "0");
        if (result == ESP_OK)
            result = nvs_set_u8(nvs, "enabled", enabled ? 1 : 0);
        if (result == ESP_OK) {
            result = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (result == ESP_OK) {
        if (!enabled) {
            destroy_client();
            set_status(host[0] ? MQTT_STATUS_DISABLED : MQTT_STATUS_NOT_CONFIG);
        } else if (s_network_available)
            mqtt_connect_broker_locked(host, port, username, pass, use_tls);
        else {
            destroy_client();
            set_status(MQTT_STATUS_WAITING_NET);
        }
    }
    mbedtls_platform_zeroize(pass, sizeof(pass));
    xSemaphoreGive(s_op_mutex);
    return result;
}

esp_err_t mqtt_connect_api(const char *host, uint32_t port, const char *username,
                           const char *password, bool use_tls, bool password_provided)
{
    return mqtt_configure_api(host, port, username, password, use_tls, password_provided, true);
}

esp_err_t mqtt_disconnect(void)
{
    if (!ensure_runtime_state())
        return ESP_ERR_NO_MEM;
    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    set_status(MQTT_STATUS_DISABLED);
    destroy_client();
    nvs_handle_t settings;
    esp_err_t result = nvs_open("mqtt", NVS_READWRITE, &settings);
    if (result == ESP_OK) {
        result = nvs_set_u8(settings, "enabled", 0);
        if (result == ESP_OK)
            result = nvs_commit(settings);
        nvs_close(settings);
    }
    xSemaphoreGive(s_op_mutex);
    return result;
}

void mqtt_clean_credentials(void)
{
    mqtt_disconnect();
    set_status(MQTT_STATUS_NOT_CONFIG);
    nvs_handle_t nvs;
    if (nvs_open("mqtt", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_erase_key(nvs, "host");
        nvs_erase_key(nvs, "port");
        nvs_erase_key(nvs, "user");
        nvs_erase_key(nvs, "pass");
        nvs_erase_key(nvs, "tls");
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}

static bool mqtt_publish_try_lock(void *context)
{
    (void)context;
    return s_op_mutex && xSemaphoreTake(s_op_mutex, 0) == pdTRUE;
}
static bool mqtt_publish_ready(void *context)
{
    (void)context;
    return s_status == MQTT_STATUS_UP && s_client != NULL;
}
static int mqtt_publish_send(void *context, const char *topic, const char *payload)
{
    (void)context;
    // Runtime actions are QoS 0, non-retained, and submitted only while online.
    // This avoids an SDK outbox replaying an old access command after reconnect.
    // A nonnegative client message id means accepted for transmission, not broker receipt.
    return esp_mqtt_client_publish(s_client, topic, payload, 0, 0, 0);
}
static void mqtt_publish_unlock(void *context)
{
    (void)context;
    xSemaphoreGive(s_op_mutex);
}

int mqtt_publish(const char *topic, const char *payload, mqtt_publish_guard_fn guard,
                 void *guard_context)
{
    if (!ensure_runtime_state())
        return -1;
    const mqtt_publish_gate_ops_t ops = {
        .try_lock = mqtt_publish_try_lock,
        .ready = mqtt_publish_ready,
        .send = mqtt_publish_send,
        .unlock = mqtt_publish_unlock,
    };
    return mqtt_publish_gate_submit(&ops, topic, payload, guard, guard_context);
}

void mqtt_set_status_callback(mqtt_status_cb_t cb)
{
    s_status_cb = cb;
    if (s_status_cb) {
        s_status_cb(s_status);
    }
}

void mqtt_subscribe(const char *topic, mqtt_message_cb_t cb)
{
    if (!ensure_runtime_state()) {
        ESP_LOGE(TAG, "runtime init failed");
        return;
    }

    xSemaphoreTake(s_subs_mutex, portMAX_DELAY);
    // Update the callback if the topic is already registered
    for (int i = 0; i < s_nsubs; i++) {
        if (strcmp(s_subs[i].topic, topic) == 0) {
            s_subs[i].cb = cb;
            xSemaphoreGive(s_subs_mutex);
            return;
        }
    }

    if (s_nsubs >= MQTT_MAX_SUBS) {
        ESP_LOGE(TAG, "mqtt_subscribe: max subscriptions (%d) reached", MQTT_MAX_SUBS);
        xSemaphoreGive(s_subs_mutex);
        return;
    }
    strlcpy(s_subs[s_nsubs].topic, topic, sizeof(s_subs[s_nsubs].topic));
    s_subs[s_nsubs].cb = cb;
    s_nsubs++;

    xSemaphoreGive(s_subs_mutex);
    xSemaphoreTake(s_op_mutex, portMAX_DELAY);
    if (s_status == MQTT_STATUS_UP && s_client) {
        esp_mqtt_client_subscribe(s_client, topic, 1);
    }
    xSemaphoreGive(s_op_mutex);
}

const char *mqtt_status_str(mqtt_status_t s)
{
    static const char *names[] = {
#define X(name, str) str,
        MQTT_STATUS_LIST
#undef X
    };
    return (s < sizeof(names) / sizeof(*names)) ? names[s] : "?";
}

mqtt_status_t mqtt_get_status(void) { return s_status; }
