// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_EXECUTOR_H
#define SKAC_EXECUTOR_H
#include "skac_access.h"
#include "skac_hardware.h"

typedef struct {
    void *context;
    // Bounded/nonblocking; caller supplies only a validated logical output map.
    // Success means driver accepted a level, not measured physical actuation.
    bool (*write_output)(void *, uint8_t output_index, bool active);
    // Enqueue ONLY; false means dropped/disabled/full, never retry GPIO.
    bool (*enqueue_mqtt)(void *, uint16_t reference, skac_event_id_t event,
                         uint64_t policy_revision);
    // Enqueue-only optional provider. Must not perform network I/O in caller.
    bool (*enqueue_http)(void *, uint16_t reference, skac_event_id_t event,
                         uint64_t policy_revision);
} skac_action_providers_t;
typedef enum {
    SKAC_ACTION_NOT_RUN = 0, SKAC_ACTION_APPLIED, SKAC_ACTION_PULSE_IGNORED,
    SKAC_ACTION_MQTT_QUEUED, SKAC_ACTION_MQTT_DROPPED,
    SKAC_ACTION_PROVIDER_FAILED, SKAC_ACTION_SKIPPED_FAULT,
    SKAC_ACTION_HTTP_QUEUED, SKAC_ACTION_HTTP_DROPPED
} skac_action_outcome_t;
typedef struct {
    skac_event_id_t event_id;
    uint16_t count;
    uint16_t capacity; // caller-owned outcomes; must cover plan->count
    bool fault_latched;
    skac_action_outcome_t *outcomes;
} skac_execution_report_t;
#define SKAC_REPORT_BUFFER(outcomes_) .capacity = (uint16_t)(sizeof(outcomes_) / sizeof((outcomes_)[0])), \
    .outcomes = (outcomes_)
typedef struct {
    bool active, uncertain;
    uint64_t pulse_deadline_ms; // zero means no pulse timer
} skac_output_state_t;
typedef struct {
    uint64_t boot_id, policy_revision, last_sequence, last_monotonic_ms;
    bool configured, armed, fault;
    skac_config_t config;
    skac_action_providers_t providers;
    skac_output_state_t outputs[SKAC_MAX_OUTPUTS];
} skac_executor_t;

// Single task owner. Init exactly once before configuration; never reset an
// active executor to change mappings or bypass consumed event IDs.
skac_result_t skac_executor_init(skac_executor_t *executor, uint64_t boot_id);
// Requires disarmed, known-inactive old outputs. Validates everything before
// calling providers, then initializes every new output inactive. On provider
// failure retains the new mapping for bounded recovery ticks, with fault latched.
skac_result_t skac_executor_configure(skac_executor_t *executor,
    const skac_config_t *config, const skac_hardware_policy_t *hardware,
    uint64_t policy_revision, const skac_action_providers_t *providers);
// Apply a validated snapshot while retaining states and pulse deadlines for
// outputs whose name (or renamed GPIO), GPIO, polarity, and enabled state match.
// Changed/removed outputs are made inactive with the old provider/map before
// switching to the new map; changed/new outputs are initialized inactive after.
// Event high-water marks are never reset. A healthy armed executor stays armed.
skac_result_t skac_executor_reconfigure(skac_executor_t *executor,
    const skac_config_t *config, const skac_hardware_policy_t *hardware,
    uint64_t policy_revision, const skac_action_providers_t *providers);
skac_result_t skac_executor_arm(skac_executor_t *executor);
skac_result_t skac_executor_disarm(skac_executor_t *executor);
// Explicit fault acknowledgment is permitted only after safe inactive recovery;
// administrative authorization belongs to the future authenticated facade.
skac_result_t skac_executor_clear_fault(skac_executor_t *executor);
// Prevalidates an entire plan before any effect. GPIO phase follows plan order;
// independent MQTT enqueue phase follows GPIO, preserving MQTT order. This is
// action execution, not authentication: never expose plan injection externally.
skac_result_t skac_executor_submit(skac_executor_t *executor,
    const skac_action_plan_t *plan, uint64_t now_ms, skac_execution_report_t *report);
// Run periodically even while disarmed/faulted. No sleeps, heap or network I/O.
skac_result_t skac_executor_tick(skac_executor_t *executor, uint64_t now_ms);
#endif
