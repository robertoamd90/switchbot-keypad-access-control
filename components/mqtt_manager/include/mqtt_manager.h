// SPDX-License-Identifier: GPL-3.0-only
// Adapted from BBB bf5822b2f4822e2722da7d9a2818482e5dfdd87b.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "mqtt_publish_gate.h"

struct cJSON;

#define MQTT_STATUS_LIST                                                                           \
    X(NOT_CONFIG, "not config")                                                                    \
    X(DISABLED, "disabled")                                                                        \
    X(WAITING_NET, "waiting net")                                                                  \
    X(CONNECTING, "connecting")                                                                    \
    X(ERROR, "error")                                                                              \
    X(UP, "up")

typedef enum {
#define X(name, str) MQTT_STATUS_##name,
    MQTT_STATUS_LIST
#undef X
} mqtt_status_t;

const char *mqtt_status_str(mqtt_status_t s);

// Callback invoked on every message received on a subscribed topic.
// topic and payload are valid only during the call — copy them if needed later.
typedef void (*mqtt_message_cb_t)(const char *topic, const char *payload, int payload_len);
typedef void (*mqtt_status_cb_t)(mqtt_status_t status);

// Connects to a broker with explicit parameters and continues reconnecting in the background.
// Requires WiFi to be configured; connectivity may come up later.
void mqtt_connect_broker(const char *host, uint32_t port, const char *username,
                         const char *password, bool use_tls);

// Loads the saved broker configuration. Disabled or unconfigured is a valid
// startup state; false means the MQTT runtime could not be initialized.
bool mqtt_init(void);

// Informs MQTT whether the network is currently available.
// When the network comes up, MQTT may start or resume a background connection attempt.
void mqtt_set_network_available(bool available);

// Retries a configured, enabled client whose initialization or start failed
// while the network stayed available. Callers bound the retry rate.
void mqtt_retry_failed_start(void);

// Disconnects from the broker (credentials remain in NVS).
esp_err_t mqtt_disconnect(void);

// Clears all MQTT credentials from NVS.
void mqtt_clean_credentials(void);

// Submits an online-only, non-retained QoS 0 publication.
// Returns 0 when the client accepts it for transmission, -1 if disconnected/error.
// Success does not confirm broker receipt or consumer processing.
int mqtt_publish(const char *topic, const char *payload, mqtt_publish_guard_fn guard,
                 void *guard_context);

// Subscribes to a topic (QoS 1) and registers a message callback.
// Updates the callback if the topic is already registered. Max 8 subscriptions.
void mqtt_subscribe(const char *topic, mqtt_message_cb_t cb);

// Returns the current MQTT connection status.
mqtt_status_t mqtt_get_status(void);

// Registers a callback invoked whenever the MQTT connection status changes.
void mqtt_set_status_callback(mqtt_status_cb_t cb);

// Saves credentials to NVS and starts connecting in the background (for programmatic use, e.g. web
// API). If password_provided is false, keeps the existing NVS password. If password_provided is
// true, password may be empty to clear the saved password.
esp_err_t mqtt_connect_api(const char *host, uint32_t port, const char *username,
                           const char *password, bool use_tls, bool password_provided);

// Save all fields even while disabled, without initiating a broker connection.
// Explicit password_provided distinguishes clearing a secret from preserving it.
esp_err_t mqtt_configure_api(const char *host, uint32_t port, const char *username,
                             const char *password, bool use_tls, bool password_provided,
                             bool enabled);

// Redacted administration snapshot. SKAC keeps one shared GPIO/MQTT action
// catalogue in access_manager; BBB's separate action/backup tables are excluded.
typedef enum { MQTT_EXPORT_VIEW_FE = 0 } mqtt_export_view_t;
struct cJSON *mqtt_config_export(mqtt_export_view_t view);
