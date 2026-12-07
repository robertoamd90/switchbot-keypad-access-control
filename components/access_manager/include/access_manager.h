// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
#include "access_settings.h"
#include "access_persist.h"
#include "access_json.h"
typedef struct {
    uint64_t keypad, sequence, seen;
    uint32_t generation, reference;
    unsigned method;
    bool failed;
} access_observed_t;
esp_err_t access_manager_start(skac_target_t);
// Called once during boot, after local access and Touch initialization.
void access_manager_start_mqtt(void);
// Applies a validated POSIX TZ rule for access schedules, serialized with
// policy evaluation (which reads TZ through localtime_r).
// Applies a validated POSIX rule; NULL (unreadable saved rule) or a failure
// leaves local time unknown. Returns whether the rule is in effect.
bool access_manager_set_timezone(const char *timezone);
bool access_manager_timezone_applied(void);
// Whether the keypad with this address is suspended (false when unknown).
bool access_manager_keypad_suspended(const uint8_t mac[6]);
// Called only by the native transport after successful supported verification.
// Copies to a fixed queue without waiting. No caller-controlled assurance flag.
void access_manager_event(const uint8_t mac[6], uint32_t generation, unsigned method,
                          uint32_t reference);
#ifdef SKAC_HTTP_HOST_TEST
cJSON *access_manager_export(void); // Legacy handler shim only; native API streams.
#endif
// Streams the status object without a JSON tree (resource plan S2b). Each call
// writes at most 320 bytes; false means unavailable or the callback stopped.
bool access_manager_status_write(access_json_callback_t, void *context);
// Runs a short CPU-only reader under the settings lock; avoids a full settings copy.
bool access_manager_read(bool (*reader)(const access_settings_t *settings, void *context), void *context);
// Single-use editor token; call only from an access_manager_read reader, so it
// is read under the same lock as the settings.
uint32_t access_manager_consumed_locked(void);
size_t access_manager_observed_count(void);
bool access_manager_observed_at(size_t index, access_observed_t *out);
esp_err_t access_manager_restore_stream(access_persist_read_fn read, void *context, size_t size,
                                        uint32_t expected_revision, bool validate_only,
                                        const char **error);
esp_err_t access_manager_edit(const cJSON *, const char **error);
// Explicit administrator request. Only a saved ID + current revision is accepted;
// no editor drafts or caller-supplied plan can reach the executor.
esp_err_t access_manager_test_action(const cJSON *, cJSON **feedback, const char **error);

typedef struct {
    uint64_t boot_id;
    uint64_t sampled_ms; // capture time, excluded from SSE change detection
    uint32_t revision;
    uint8_t count;
    bool armed, fault, updating;
    struct {
        char name[SKAC_OUTPUT_NAME_SIZE];
        int8_t gpio;
        bool active_low, disabled, active, uncertain, driven;
        uint64_t pulse_deadline_ms;
    } outputs[SKAC_MAX_OUTPUTS];
} access_output_snapshot_t;
// Copies commanded executor state under its owner lock, never reads relay feedback.
bool access_manager_output_snapshot(access_output_snapshot_t *);
// Internal lifecycle operation, not an event injection or public policy command.
esp_err_t access_manager_reconcile_keypad(const uint8_t mac[6], uint32_t generation, const char *name);
esp_err_t access_manager_forget_keypad(const uint8_t mac[6]);

// Explicit administrator-initiated update maintenance: safe inactive outputs.
esp_err_t access_manager_pause_outputs(bool paused);

// Nonsecret access-only configuration export; no Wi-Fi/admin/pair keys or tokens.
cJSON *access_manager_config_export(void);

// Local startup health only; does not require Wi-Fi, broker or internet.
bool access_manager_healthy(void);
