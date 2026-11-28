// SPDX-License-Identifier: GPL-3.0-only
#include "skac_executor.h"
#include <string.h>

static bool all_inactive(const skac_executor_t *x)
{
    for (size_t i = 0; i < x->config.output_count; ++i)
        if (x->outputs[i].active || x->outputs[i].uncertain) return false;
    return true;
}
static bool write_output(skac_executor_t *x, uint8_t index, bool active)
{
    if (!x->providers.write_output(x->providers.context, index, active)) {
        x->outputs[index].uncertain = true;
        x->fault = true;
        x->armed = false;
        return false;
    }
    x->outputs[index].active = active;
    x->outputs[index].uncertain = false;
    if (!active) x->outputs[index].pulse_deadline_ms = 0;
    return true;
}
skac_result_t skac_executor_init(skac_executor_t *x, uint64_t boot)
{
    if (!x || !boot) return SKAC_INVALID;
    memset(x, 0, sizeof(*x));
    x->boot_id = boot;
    return SKAC_OK;
}
skac_result_t skac_executor_configure(skac_executor_t *x, const skac_config_t *config,
    const skac_hardware_policy_t *hardware, uint64_t revision,
    const skac_action_providers_t *providers)
{
    if (!x || !x->boot_id || !providers || !revision) return SKAC_INVALID;
    if (x->armed || x->fault || (x->configured && !all_inactive(x))) return SKAC_CONFLICT;
    skac_result_t r = skac_hardware_validate(config, hardware, NULL);
    if (r != SKAC_OK) return r;
    if (config->output_count && (!config->generation || !providers->write_output)) return SKAC_INVALID;
    if (x->configured) {
        if (revision <= x->policy_revision || config->generation < x->config.generation ||
            config->target != x->config.target) return SKAC_CONFLICT;
        if (config->generation == x->config.generation) {
            uint8_t old_wire[SKAC_CONFIG_WIRE_MAX], new_wire[SKAC_CONFIG_WIRE_MAX];
            size_t old_n = 0, new_n = 0;
            r = skac_config_encode(&x->config, old_wire, sizeof(old_wire), &old_n);
            if (r != SKAC_OK) return r;
            r = skac_config_encode(config, new_wire, sizeof(new_wire), &new_n);
            if (r != SKAC_OK) return r;
            if (old_n != new_n || memcmp(old_wire, new_wire, old_n)) return SKAC_CONFLICT;
        }
    }
    x->config = *config;
    x->providers = *providers;
    x->policy_revision = revision;
    x->configured = true;
    memset(x->outputs, 0, sizeof(x->outputs));
    bool failed = false;
    // New output levels are unknown until the provider confirms inactive. Native
    // provider must latch inactive before direction-enable; not implemented here.
    for (uint8_t i = 0; i < config->output_count; ++i) {
        if (config->outputs[i].disabled) {
            // Disabled entities remain configured but are not initialized or armed.
            x->outputs[i] = (skac_output_state_t){0};
            continue;
        }
        x->outputs[i].uncertain = true;
        if (!write_output(x, i, false)) failed = true;
    }
    return failed ? SKAC_PROVIDER_ERROR : SKAC_OK;
}
skac_result_t skac_executor_arm(skac_executor_t *x)
{
    if (!x || !x->boot_id) return SKAC_INVALID;
    if (!x->configured || x->armed || x->fault || !all_inactive(x)) return SKAC_CONFLICT;
    x->armed = true;
    return SKAC_OK;
}
skac_result_t skac_executor_disarm(skac_executor_t *x)
{
    if (!x || !x->boot_id || !x->configured) return SKAC_INVALID;
    x->armed = false;
    for (uint8_t i = 0; i < x->config.output_count; ++i)
        if (x->outputs[i].active || x->outputs[i].uncertain) (void)write_output(x, i, false);
    return x->fault ? SKAC_PROVIDER_ERROR : SKAC_OK;
}
skac_result_t skac_executor_clear_fault(skac_executor_t *x)
{
    if (!x || !x->boot_id || !x->configured) return SKAC_INVALID;
    if (x->armed || !all_inactive(x)) return SKAC_CONFLICT;
    x->fault = false;
    return SKAC_OK;
}
static skac_result_t validate_plan(const skac_executor_t *x, const skac_action_plan_t *p,
                                   uint64_t now)
{
    if (!p || p->decision != SKAC_DECISION_ALLOW || !p->count || p->count > SKAC_PLAN_ACTIONS)
        return SKAC_INVALID;
    if (!x->configured || !x->armed || x->fault || p->policy_revision != x->policy_revision ||
        p->hardware_generation != x->config.generation || p->event_id.boot != x->boot_id ||
        !p->event_id.sequence || p->event_id.sequence <= x->last_sequence)
        return SKAC_CONFLICT;
    if (now < x->last_monotonic_ms) return SKAC_INVALID;
    uint8_t used = 0;
    for (size_t i = 0; i < p->count; ++i) {
        const skac_action_t *a = &p->actions[i].action;
        if (!a->id || !p->actions[i].rule_id) return SKAC_INVALID;
        if (a->kind == SKAC_ACTION_MQTT) {
            if (!a->mqtt_reference || a->output_index) return SKAC_INVALID;
            continue;
        }
        if (a->output_index >= x->config.output_count || a->mqtt_reference) return SKAC_INVALID;
        const uint8_t mask = (uint8_t)(1u << a->output_index);
        if (used & mask) return SKAC_CONFLICT;
        used |= mask;
        const skac_output_t *o = &x->config.outputs[a->output_index];
        if (o->disabled) return SKAC_DENIED;
        if (a->kind == SKAC_ACTION_PULSE) {
            if (o->mode != SKAC_OUTPUT_PULSE) return SKAC_CONFLICT;
            if (now > UINT64_MAX - o->pulse_ms) return SKAC_CAPACITY;
        } else if (a->kind == SKAC_ACTION_SET_ACTIVE || a->kind == SKAC_ACTION_SET_INACTIVE) {
            if (o->mode != SKAC_OUTPUT_STATE) return SKAC_CONFLICT;
        } else return SKAC_UNSUPPORTED;
    }
    return SKAC_OK;
}
skac_result_t skac_executor_submit(skac_executor_t *x, const skac_action_plan_t *p,
    uint64_t now, skac_execution_report_t *report)
{
    if (!report) return SKAC_INVALID;
    memset(report, 0, sizeof(*report));
    if (!x || !x->boot_id) return SKAC_INVALID;
    const skac_result_t valid = validate_plan(x, p, now);
    if (valid != SKAC_OK) return valid;
    x->last_sequence = p->event_id.sequence;
    x->last_monotonic_ms = now;
    report->event_id = p->event_id;
    report->count = p->count;
    // Prevalidation above is complete: no admission failure can partially execute.
    for (size_t i = 0; i < p->count; ++i) {
        const skac_action_t *a = &p->actions[i].action;
        if (a->kind == SKAC_ACTION_MQTT) continue;
        if (x->fault) {
            report->outcomes[i] = SKAC_ACTION_SKIPPED_FAULT;
            continue;
        }
        skac_output_state_t *state = &x->outputs[a->output_index];
        if (a->kind == SKAC_ACTION_PULSE && state->active) {
            report->outcomes[i] = SKAC_ACTION_PULSE_IGNORED;
            continue; // Never extend an existing pulse.
        }
        const bool active = a->kind != SKAC_ACTION_SET_INACTIVE;
        if (state->active != active && !write_output(x, a->output_index, active)) {
            report->outcomes[i] = SKAC_ACTION_PROVIDER_FAILED;
            continue;
        }
        if (a->kind == SKAC_ACTION_PULSE) state->pulse_deadline_ms = now + x->config.outputs[a->output_index].pulse_ms;
        report->outcomes[i] = SKAC_ACTION_APPLIED;
    }
    // On a local driver fault, immediately attempt safe shutdown of any already
    // active/uncertain outputs. This cannot undo physical effects already made.
    if (x->fault) (void)skac_executor_disarm(x);
    report->fault_latched = x->fault;
    // Broker absence/failure cannot delay or undo the completed local phase.
    for (size_t i = 0; i < p->count; ++i) {
        const skac_action_t *a = &p->actions[i].action;
        if (a->kind != SKAC_ACTION_MQTT) continue;
        const bool queued = x->providers.enqueue_mqtt && x->providers.enqueue_mqtt(
            x->providers.context, a->mqtt_reference, p->event_id, p->policy_revision);
        report->outcomes[i] = queued ? SKAC_ACTION_MQTT_QUEUED : SKAC_ACTION_MQTT_DROPPED;
    }
    return x->fault ? SKAC_PROVIDER_ERROR : SKAC_OK;
}
skac_result_t skac_executor_tick(skac_executor_t *x, uint64_t now)
{
    if (!x || !x->boot_id || !x->configured || now < x->last_monotonic_ms) return SKAC_INVALID;
    x->last_monotonic_ms = now;
    for (uint8_t i = 0; i < x->config.output_count; ++i) {
        const skac_output_state_t *s = &x->outputs[i];
        if (s->uncertain || (s->active && (x->fault || !x->armed ||
            (s->pulse_deadline_ms && now >= s->pulse_deadline_ms))))
            (void)write_output(x, i, false);
    }
    return x->fault ? SKAC_PROVIDER_ERROR : SKAC_OK;
}
