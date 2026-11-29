// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "skac_access.h"
#include "cJSON.h"
#define ACCESS_LABEL_SIZE 48
#define ACCESS_TOPIC_SIZE 64
#define ACCESS_PAYLOAD_SIZE 96
#define ACCESS_JSON_MAX (40u * 1024u)
#define ACCESS_STATE_MAX ACCESS_JSON_MAX
#if defined(CONFIG_IDF_TARGET_ESP32C3)
#define ACCESS_HTTP_JSON_MAX (8u * 1024u)
#else
#define ACCESS_HTTP_JSON_MAX ACCESS_JSON_MAX
#endif
// Names/publish data are configuration, never PIN values or biometric data.
typedef struct {
    char name[ACCESS_LABEL_SIZE], topic[ACCESS_TOPIC_SIZE], payload[ACCESS_PAYLOAD_SIZE];
} access_action_info_t;
typedef struct {
    uint64_t id;
    uint32_t generation;
    char lock_name[ACCESS_LABEL_SIZE];
} access_device_t;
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
bool access_device_id(const char *, uint64_t *);
void access_device_text(uint64_t, char out[18]);
skac_result_t access_settings_validate(const access_settings_t *);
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
skac_result_t access_settings_restore(const cJSON *, skac_target_t, access_settings_t *);
