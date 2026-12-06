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
static bool config_equal(const skac_config_t *a, const skac_config_t *b)
{
    uint8_t aw[SKAC_CONFIG_WIRE_MAX], bw[SKAC_CONFIG_WIRE_MAX];
    size_t an = 0, bn = 0;
    return skac_config_encode(a, aw, sizeof(aw), &an) == SKAC_OK &&
           skac_config_encode(b, bw, sizeof(bw), &bn) == SKAC_OK &&
           an == bn && memcmp(aw, bw, an) == 0;
}
static bool same_output_identity(const skac_output_t *a, const skac_output_t *b)
{
    return a->gpio == b->gpio && a->active_low == b->active_low && a->disabled == b->disabled;
}
static void match_outputs(const skac_config_t *old, const skac_config_t *next,
                         int8_t old_for_new[SKAC_MAX_OUTPUTS])
{
    bool old_used[SKAC_MAX_OUTPUTS] = {0};
    for (size_t n = 0; n < next->output_count; ++n) old_for_new[n] = -1;
    // Stable names take precedence even when a GPIO is being changed.
    for (size_t n = 0; n < next->output_count; ++n) {
        for (size_t o = 0; o < old->output_count; ++o) {
            if (!old_used[o] && !strcmp(next->outputs[n].name, old->outputs[o].name)) {
                old_for_new[n] = (int8_t)o;
                old_used[o] = true;
                break;
            }
        }
    }
    // A rename preserves identity only when the physical GPIO is unchanged.
    for (size_t n = 0; n < next->output_count; ++n) {
        if (old_for_new[n] >= 0) continue;
        for (size_t o = 0; o < old->output_count; ++o) {
            if (!old_used[o] && next->outputs[n].gpio == old->outputs[o].gpio) {
                old_for_new[n] = (int8_t)o;
                old_used[o] = true;
                break;
            }
        }
    }
}
static bool turn_off_old(skac_executor_t *x, uint8_t i)
{
    if (x->config.outputs[i].disabled) {
        x->outputs[i].pulse_deadline_ms = 0;
        x->outputs[i].active = false;
        x->outputs[i].uncertain = false;
        return true;
    }
    // Always issue the old-map inactive level before releasing/replacing its
    // GPIO ownership, even when software already believes the level is inactive.
    return write_output(x, i, false);
}
skac_result_t skac_executor_reconfigure(skac_executor_t *x, const skac_config_t *config,
    const skac_hardware_policy_t *hardware, uint64_t revision,
    const skac_action_providers_t *providers)
{
    if (!x || !x->boot_id || !providers || !revision) return SKAC_INVALID;
    if (x->fault) return SKAC_CONFLICT;
    skac_result_t r = skac_hardware_validate(config, hardware, NULL);
    if (r != SKAC_OK) return r;
    if (config->output_count && (!config->generation || !providers->write_output)) return SKAC_INVALID;
    int8_t old_for_new[SKAC_MAX_OUTPUTS];
    bool retain[SKAC_MAX_OUTPUTS] = {0};
    skac_output_state_t next_state[SKAC_MAX_OUTPUTS] = {0};
    if (!x->configured) {
        for (size_t i = 0; i < config->output_count; ++i) old_for_new[i] = -1;
    }
    if (x->configured) {
        if (revision <= x->policy_revision || config->generation < x->config.generation ||
            config->target != x->config.target) return SKAC_CONFLICT;
        if (config->generation == x->config.generation && !config_equal(config, &x->config))
            return SKAC_CONFLICT;
        match_outputs(&x->config, config, old_for_new);
        for (uint8_t n = 0; n < config->output_count; ++n) {
            const int old_i = old_for_new[n];
            if (old_i < 0 || !same_output_identity(&x->config.outputs[old_i], &config->outputs[n]))
                continue;
            retain[n] = true;
            next_state[n] = x->outputs[old_i];
        }
    }

    // First make every changed or removed old output safe while its old map is
    // still installed. Continue attempting all shutdowns after the first fault.
    bool old_failed = false;
    if (x->configured) {
        for (uint8_t o = 0; o < x->config.output_count; ++o) {
            bool preserved = false;
            for (uint8_t n = 0; n < config->output_count; ++n)
                if (retain[n] && old_for_new[n] == (int8_t)o) { preserved = true; break; }
            if (!preserved && !turn_off_old(x, o)) old_failed = true;
        }
        if (old_failed) {
            x->fault = true;
            x->armed = false;
            // Conservative fault handling: attempt to shut down retained active
            // outputs too, still using the old map, before returning.
            for (uint8_t o = 0; o < x->config.output_count; ++o)
                if (x->outputs[o].active || x->outputs[o].uncertain) (void)turn_off_old(x, o);
            return SKAC_PROVIDER_ERROR;
        }
    }

    const bool was_armed = x->armed;
    x->config = *config;
    x->providers = *providers;
    x->policy_revision = revision;
    x->configured = true;
    memset(x->outputs, 0, sizeof(x->outputs));
    bool failed = false;
    for (uint8_t i = 0; i < config->output_count; ++i) {
        if (retain[i]) {
            x->outputs[i] = next_state[i];
            continue;
        }
        if (config->outputs[i].disabled) continue;
        // New output levels are unknown until the provider confirms inactive.
        x->outputs[i].uncertain = true;
        if (!write_output(x, i, false)) failed = true;
    }
    x->armed = was_armed && !failed && !x->fault;
    if (failed || x->fault) {
        x->fault = true;
        x->armed = false;
        // A failed new-map initialization invalidates the safety assumption for
        // all retained live outputs, so attempt inactive on each one as well.
        for (uint8_t i = 0; i < config->output_count; ++i)
            if (x->outputs[i].active || x->outputs[i].uncertain) (void)write_output(x, i, false);
    }
    return (failed || x->fault) ? SKAC_PROVIDER_ERROR : SKAC_OK;
}
skac_result_t skac_executor_configure(skac_executor_t *x, const skac_config_t *config,
    const skac_hardware_policy_t *hardware, uint64_t revision,
    const skac_action_providers_t *providers)
{
    if (!x || x->armed || x->fault || (x->configured && !all_inactive(x))) return SKAC_CONFLICT;
    return skac_executor_reconfigure(x, config, hardware, revision, providers);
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
    // Only evaluator plans: ALLOW, or a known-credential denial carrying its
    // KO/ALWAYS assignments (ADR-041). Every other decision is rejected here.
    if (!p || (p->decision != SKAC_DECISION_ALLOW && !skac_decision_known_denial(p->decision)) || !p->count || p->count > SKAC_PLAN_ACTIONS ||
        !p->actions || p->count > p->capacity)
        return SKAC_INVALID;
    if (!x->configured || !x->armed || x->fault || p->policy_revision != x->policy_revision ||
        p->hardware_generation != x->config.generation || p->event_id.boot != x->boot_id ||
        !p->event_id.sequence || p->event_id.sequence <= x->last_sequence)
        return SKAC_CONFLICT;
    if (now < x->last_monotonic_ms) return SKAC_INVALID;
    for (size_t i = 0; i < p->count; ++i) {
        const skac_action_t *a = &p->actions[i].action;
        if (!a->id || !p->actions[i].rule_id) return SKAC_INVALID;
        if (a->disabled) return SKAC_DENIED;
        if (a->kind == SKAC_ACTION_MQTT) {
            if (!a->mqtt_reference || a->escape_mode > SKAC_ESCAPE_JSON || a->pulse_ms) return SKAC_INVALID;
            continue;
        }
        if (a->kind == SKAC_ACTION_HTTP) {
            if (!a->http_reference || a->escape_mode > SKAC_ESCAPE_JSON || a->pulse_ms) return SKAC_INVALID;
            continue;
        }
        if (a->output_index >= x->config.output_count || a->mqtt_reference) return SKAC_INVALID;
        const skac_output_t *o = &x->config.outputs[a->output_index];
        if (o->disabled) return SKAC_DENIED;
        if (a->kind == SKAC_ACTION_PULSE) {
            if (!a->pulse_ms || a->pulse_ms > SKAC_PULSE_MAX_MS) return SKAC_INVALID;
            if (now > UINT64_MAX - a->pulse_ms) return SKAC_CAPACITY;
        } else if (a->kind == SKAC_ACTION_SET_ACTIVE || a->kind == SKAC_ACTION_SET_INACTIVE ||
                   a->kind == SKAC_ACTION_TOGGLE) {
            if (a->pulse_ms) return SKAC_INVALID;
        } else return SKAC_UNSUPPORTED;
    }
    return SKAC_OK;
}
skac_result_t skac_executor_submit(skac_executor_t *x, const skac_action_plan_t *p,
    uint64_t now, skac_execution_report_t *report)
{
    if (!report) return SKAC_INVALID;
    skac_action_outcome_t *const outcomes = report->outcomes;
    const uint16_t capacity = outcomes ? report->capacity : 0;
    memset(report, 0, sizeof(*report));
    report->outcomes = outcomes;
    report->capacity = capacity;
    if (!x || !x->boot_id) return SKAC_INVALID;
    const skac_result_t valid = validate_plan(x, p, now);
    if (valid != SKAC_OK) return valid;
    // The report must hold every outcome; checked before any effect.
    if (p->count > capacity) return SKAC_INVALID;
    memset(outcomes, 0, p->count * sizeof(outcomes[0]));
    x->last_sequence = p->event_id.sequence;
    x->last_monotonic_ms = now;
    report->event_id = p->event_id;
    report->count = p->count;
    // Prevalidation above is complete: no admission failure can partially execute.
    for (size_t i = 0; i < p->count; ++i) {
        const skac_action_t *a = &p->actions[i].action;
        if (a->kind == SKAC_ACTION_MQTT || a->kind == SKAC_ACTION_HTTP) continue;
        if (x->fault) {
            report->outcomes[i] = SKAC_ACTION_SKIPPED_FAULT;
            continue;
        }
        skac_output_state_t *state = &x->outputs[a->output_index];
        if (state->active && state->pulse_deadline_ms && now >= state->pulse_deadline_ms) {
            if (!write_output(x, a->output_index, false)) {
                report->outcomes[i] = SKAC_ACTION_PROVIDER_FAILED;
                continue;
            }
        }
        bool active;
        if (a->kind == SKAC_ACTION_PULSE || a->kind == SKAC_ACTION_SET_ACTIVE) active = true;
        else if (a->kind == SKAC_ACTION_SET_INACTIVE) active = false;
        else active = !state->active; // TOGGLE observes the state after due-pulse expiry.
        if (a->kind != SKAC_ACTION_PULSE) state->pulse_deadline_ms = 0;
        if (state->active != active && !write_output(x, a->output_index, active)) {
            report->outcomes[i] = SKAC_ACTION_PROVIDER_FAILED;
            continue;
        }
        if (a->kind == SKAC_ACTION_PULSE) state->pulse_deadline_ms = now + a->pulse_ms;
        report->outcomes[i] = SKAC_ACTION_APPLIED;
    }
    // On a local driver fault, immediately attempt safe shutdown of any already
    // active/uncertain outputs. This cannot undo physical effects already made.
    if (x->fault) (void)skac_executor_disarm(x);
    report->fault_latched = x->fault;
    // Broker absence/failure cannot delay or undo the completed local phase.
    for (size_t i = 0; i < p->count; ++i) {
        const skac_action_t *a = &p->actions[i].action;
        if (a->kind == SKAC_ACTION_MQTT) {
            const bool queued = x->providers.enqueue_mqtt && x->providers.enqueue_mqtt(
                x->providers.context, a->mqtt_reference, p->event_id, p->policy_revision);
            report->outcomes[i] = queued ? SKAC_ACTION_MQTT_QUEUED : SKAC_ACTION_MQTT_DROPPED;
        } else if (a->kind == SKAC_ACTION_HTTP) {
            const bool queued = x->providers.enqueue_http && x->providers.enqueue_http(
                x->providers.context, a->http_reference, p->event_id, p->policy_revision);
            report->outcomes[i] = queued ? SKAC_ACTION_HTTP_QUEUED : SKAC_ACTION_HTTP_DROPPED;
        }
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
