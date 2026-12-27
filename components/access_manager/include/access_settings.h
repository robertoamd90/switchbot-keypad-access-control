// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "skac_access.h"
#include "cJSON.h"
#define ACCESS_LABEL_SIZE 48
#define ACCESS_TOPIC_SIZE 64
// MQTT payloads up to ACCESS_PAYLOAD_SIZE - 1 bytes stay in the action record;
// longer ones use the same shared allocation as HTTP requests.
#define ACCESS_PAYLOAD_SIZE 92
#define ACCESS_MQTT_PAYLOAD_MAX 2048u
#define ACCESS_JSON_MAX (40u * 1024u)
#define ACCESS_STATE_MAX ACCESS_JSON_MAX
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define ACCESS_HTTP_JSON_MAX (8u * 1024u)
#else
#define ACCESS_HTTP_JSON_MAX ACCESS_JSON_MAX
#endif
// HTTP strings and their decoded byte budgets exclude the NUL terminators.
#define ACCESS_HTTP_DATA_SIZE 156u
#define ACCESS_HTTP_INLINE_MAX 153u
#define ACCESS_HTTP_URL_MAX 1024u
#define ACCESS_HTTP_HEADERS_MAX 1024u
#define ACCESS_HTTP_BODY_MAX 2048u
#define ACCESS_HTTP_CONTENT_MAX 3072u
typedef struct {
    uint32_t refs;
    uint16_t lengths[3];
    char strings[];
} access_http_data_t;

// Names/publish data are configuration, never PIN values or biometric data.
typedef struct {
    char name[ACCESS_LABEL_SIZE];
    union {
        struct {
            char topic[ACCESS_TOPIC_SIZE];
            union {
                char payload[ACCESS_PAYLOAD_SIZE];
                access_http_data_t *payload_external; // {0, 0, payload} lengths
            };
            bool payload_is_external;
        };
        struct {
            uint8_t method;
            bool is_external;
            uint16_t timeout_ms;
            union {
                char data[ACCESS_HTTP_DATA_SIZE];
                access_http_data_t *external;
            };
        } http;
    };
} access_action_info_t;
typedef enum {
    ACCESS_HTTP_GET = 1, ACCESS_HTTP_POST, ACCESS_HTTP_PUT,
    ACCESS_HTTP_PATCH, ACCESS_HTTP_DELETE
} access_http_method_t;
bool access_http_pack(access_action_info_t *, access_http_method_t, uint16_t,
                      const char *, const char *, const char *);
// Builder interface for decoding. Initialize fresh HTTP storage, fill exactly
// three terminated strings, then validate before publishing the allocation.
bool access_http_storage_init(access_action_info_t *, const uint16_t lengths[3]);
char *access_http_storage(access_action_info_t *);
bool access_http_storage_valid(const access_action_info_t *);
void access_http_retain(const access_action_info_t *);
void access_http_release(access_action_info_t *);
void access_http_data_retain(access_http_data_t *);
void access_http_data_release(access_http_data_t *);
// Shared allocation of an HTTP or MQTT action, NULL when its content is inline.
access_http_data_t *access_action_external(skac_action_kind_t, const access_action_info_t *);
void access_action_retain(skac_action_kind_t, const access_action_info_t *);
void access_action_release(skac_action_kind_t, access_action_info_t *);
// Initialize fresh payload storage. The caller fills exactly length bytes;
// the terminator is already set. NULL when too long or out of memory.
char *access_mqtt_payload_init(access_action_info_t *, size_t length);
// NULL when the stored payload is malformed.
const char *access_mqtt_payload(const access_action_info_t *);
void access_http_unpack(const access_action_info_t *, const char **, const char **, const char **);
typedef struct {
    const char *line;
    size_t length;
} access_http_bearer_t;
// Borrow a unique, well-formed Bearer header. A NULL line means no Bearer
// header. Ambiguous Authorization data must not be shown in the editor.
bool access_http_split_bearer(const char *headers, access_http_bearer_t *bearer);
const char *access_http_method(const access_action_info_t *);
// Enabled HTTP headers/bodies and MQTT payloads must validate against worst-case
// metadata limits and escaping rules; disabled actions are checked when enabled.
bool access_action_template_valid(const skac_action_t *, const access_action_info_t *);
// The keypad's Lock button is its credential with method NONE (skac_access.h).
// A suspended keypad keeps its association, credentials and rules; its events
// are still identified and recorded, but run no action and consume nothing.
typedef struct {
    uint64_t id;
    uint32_t generation;
    bool suspended;
} access_device_t;
// JSON profile schema: the only one written and read (ADR-042).
#define ACCESS_PROFILE_SCHEMA 8
typedef struct {
    char name[ACCESS_LABEL_SIZE];
    uint64_t gpio, reserved_gpio;
    bool configured;
} access_board_t;
typedef struct {
    uint32_t revision;
    access_board_t board;
    skac_config_t hardware;
    skac_access_t core; // one shared policy; runtime marks are never serialized
    access_action_info_t actions[SKAC_MAX_ACTIONS];
    access_device_t devices[SKAC_MAX_KEYPADS];
    size_t device_count;
} access_settings_t;
void access_settings_init(access_settings_t *, skac_target_t);
// Clone into fresh storage. Move replaces an initialized destination and
// empties its source. Release empties owned settings and accepts NULL.
void access_settings_clone(access_settings_t *dest, const access_settings_t *source);
void access_settings_move(access_settings_t *dest, access_settings_t *source);
void access_settings_release(access_settings_t *);
void access_settings_redact_http(access_settings_t *);
bool access_device_id(const char *, uint64_t *);
void access_device_text(uint64_t, char out[18]);
skac_result_t access_settings_validate(const access_settings_t *);
// Returns the first enabled action whose template is invalid, or SKAC_MAX_ACTIONS.
size_t access_settings_invalid_template(const access_settings_t *);
// Disable only grants that use outputs whose pin, polarity or enabled state changed.
void access_settings_revalidate_wiring(access_settings_t *candidate,
                                       const skac_config_t *previous);
// Synchronize a live access profile with the generation in the pairing store.
skac_result_t access_settings_bind_keypad(access_settings_t *, uint64_t keypad, uint32_t generation);
// Native association removal: purge only this device's credentials and rules.
skac_result_t access_settings_forget(access_settings_t *, uint64_t keypad);
cJSON *access_board_export(const access_settings_t *);
// Mutates a caller-owned candidate only. No persistence, drivers or authorization.
skac_result_t access_settings_edit(access_settings_t *, const cJSON *, const char **error);
// Applies an {"op":"restore"} command directly over a private candidate with the
// same checks as the edit API. On failure the candidate is partial; discard it.
skac_result_t access_settings_restore_edit(access_settings_t *, const cJSON *, const char **error);
cJSON *access_settings_export(const access_settings_t *);
// Decode into fresh storage. Failure leaves an empty, releasable destination.
skac_result_t access_settings_restore(const cJSON *, skac_target_t, access_settings_t *);
