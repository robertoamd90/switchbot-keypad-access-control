// SPDX-License-Identifier: GPL-3.0-only
#include "skac_access.h"
#include "skac_event_internal.h"
#include <string.h>

static bool method_valid(skac_method_t m)
{
    return m == SKAC_METHOD_PIN || m == SKAC_METHOD_FINGERPRINT || m == SKAC_METHOD_NFC;
}
static bool key_equal(const skac_credential_key_t *a, const skac_credential_key_t *b)
{
    return a->keypad == b->keypad && a->pairing_generation == b->pairing_generation &&
           a->method == b->method && a->device_reference == b->device_reference;
}
static bool label_valid(const char *text,size_t cap){return skac_label_valid(text,cap);}
static const skac_credential_t *credential_by_id(const skac_access_policy_t *p, uint32_t id)
{
    for (size_t i = 0; i < p->credential_count; ++i)
        if (p->credentials[i].id == id) return &p->credentials[i];
    return NULL;
}
static const skac_action_t *action_by_id(const skac_access_policy_t *p, uint32_t id)
{
    for (size_t i = 0; i < p->action_count; ++i)
        if (p->actions[i].id == id) return &p->actions[i];
    return NULL;
}
static bool same_selector(const skac_rule_t *a, const skac_rule_t *b)
{
    return a->event_kind == b->event_kind && a->credential_id == b->credential_id &&
           a->keypad == b->keypad && a->pairing_generation == b->pairing_generation;
}
skac_result_t skac_access_policy_validate(const skac_access_policy_t *p)
{
    if (!p || p->credential_count > SKAC_MAX_CREDENTIALS || p->rule_count > SKAC_MAX_RULES ||
        p->action_count > SKAC_MAX_ACTIONS || p->output_count > SKAC_MAX_OUTPUTS)
        return SKAC_INVALID;
    if (p->output_count && !p->hardware_generation) return SKAC_INVALID;
    for (size_t i = 0; i < p->output_count; ++i)
        if (p->output_modes[i] != SKAC_OUTPUT_PULSE && p->output_modes[i] != SKAC_OUTPUT_STATE)
            return SKAC_UNSUPPORTED;
    for (size_t i = 0; i < p->credential_count; ++i) {
        const skac_credential_t *c = &p->credentials[i];
        if (!c->id || !c->key.keypad || !c->key.pairing_generation ||
            !method_valid(c->key.method) || !label_valid(c->label, sizeof(c->label)))
            return SKAC_INVALID;
        for (size_t j = 0; j < i; ++j)
            if (c->id == p->credentials[j].id || key_equal(&c->key, &p->credentials[j].key))
                return SKAC_CONFLICT;
    }
    for (size_t i = 0; i < p->action_count; ++i) {
        const skac_action_t *a = &p->actions[i];
        if (!a->id) return SKAC_INVALID;
        for (size_t j = 0; j < i; ++j)
            if (a->id == p->actions[j].id) return SKAC_CONFLICT;
        if (a->kind == SKAC_ACTION_MQTT) {
            if (!a->mqtt_reference || a->output_index) return SKAC_INVALID;
        } else {
            if (a->output_index >= p->output_count || a->mqtt_reference) return SKAC_INVALID;
            const skac_output_mode_t mode = p->output_modes[a->output_index];
            if (a->kind == SKAC_ACTION_PULSE) {
                if (mode != SKAC_OUTPUT_PULSE) return SKAC_CONFLICT;
            } else if (a->kind == SKAC_ACTION_SET_ACTIVE || a->kind == SKAC_ACTION_SET_INACTIVE) {
                if (mode != SKAC_OUTPUT_STATE) return SKAC_CONFLICT;
            } else return SKAC_UNSUPPORTED;
        }
    }
    for (size_t i = 0; i < p->rule_count; ++i) {
        const skac_rule_t *r = &p->rules[i];
        if (!r->id || !r->action_count || r->action_count > SKAC_RULE_ACTIONS) return SKAC_INVALID;
        if (r->event_kind == SKAC_EVENT_CREDENTIAL) {
            if (!credential_by_id(p, r->credential_id) || r->keypad || r->pairing_generation) return SKAC_INVALID;
        } else if (r->event_kind == SKAC_EVENT_LOCK) {
            if (r->credential_id || !r->keypad || !r->pairing_generation) return SKAC_INVALID;
        } else return SKAC_UNSUPPORTED;
        for (size_t j = 0; j < i; ++j)
            if (r->id == p->rules[j].id) return SKAC_CONFLICT;
        for (size_t a = 0; a < r->action_count; ++a) {
            const skac_action_t *action = action_by_id(p, r->action_ids[a]);
            if (!action) return SKAC_INVALID;
            for (size_t b = 0; b < a; ++b) {
                const skac_action_t *other = action_by_id(p, r->action_ids[b]);
                if (action->id == other->id || (action->kind != SKAC_ACTION_MQTT &&
                    other->kind != SKAC_ACTION_MQTT && action->output_index == other->output_index))
                    return SKAC_CONFLICT;
            }
        }
        if (!r->enabled) continue;
        size_t selector_actions = r->action_count;
        for (size_t j = 0; j < i; ++j) {
            const skac_rule_t *prev = &p->rules[j];
            if (!prev->enabled || !same_selector(r, prev)) continue;
            selector_actions += prev->action_count;
            if (selector_actions > SKAC_PLAN_ACTIONS) return SKAC_CAPACITY;
            for (size_t a = 0; a < r->action_count; ++a) {
                const skac_action_t *action = action_by_id(p, r->action_ids[a]);
                if (action->kind == SKAC_ACTION_MQTT) continue;
                for (size_t b = 0; b < prev->action_count; ++b) {
                    const skac_action_t *other = action_by_id(p, prev->action_ids[b]);
                    if (other->kind != SKAC_ACTION_MQTT && action->output_index == other->output_index)
                        return SKAC_CONFLICT;
                }
            }
        }
    }
    return SKAC_OK;
}
skac_result_t skac_access_init(skac_access_t *c, uint64_t boot, uint64_t keypad, uint64_t generation)
{
    if (!c || !boot || !keypad || !generation) return SKAC_INVALID;
    memset(c, 0, sizeof(*c));
    c->boot_id = boot;
    c->keypad = keypad;
    c->pairing_generation = generation;
    c->keypad_count=1;c->keypads[0].keypad=keypad;c->keypads[0].generation=generation;
    return SKAC_OK;
}
static bool bound(const skac_access_t *c,uint64_t keypad,uint64_t generation)
{
    for(size_t i=0;i<c->keypad_count;i++)
        if(c->keypads[i].keypad==keypad && c->keypads[i].generation==generation)return true;
    return false;
}
skac_result_t skac_access_bind_keypad(skac_access_t *c,uint64_t keypad,uint64_t generation,uint64_t expected)
{
    if(!c || !c->boot_id || !keypad || !generation)return SKAC_INVALID;
    if(c->revision!=expected)return SKAC_CONFLICT;
    if(c->revision==UINT64_MAX)return SKAC_CAPACITY;
    size_t slot=c->keypad_count;
    for(size_t i=0;i<c->keypad_count;i++)if(c->keypads[i].keypad==keypad){slot=i;break;}
    if(slot==c->keypad_count && slot==SKAC_MAX_KEYPADS)return SKAC_CAPACITY;
    if(slot<c->keypad_count && generation<=c->keypads[slot].generation)return SKAC_CONFLICT;
    // Remove dependent rules before compacting their credential records.
    for(size_t i=0;i<c->policy.rule_count;) {
        skac_rule_t *r=&c->policy.rules[i];
        const skac_credential_t *credential=credential_by_id(&c->policy,r->credential_id);
        if((r->event_kind==SKAC_EVENT_LOCK && r->keypad==keypad) ||
           (credential && credential->key.keypad==keypad)) {
            memmove(r,r+1,(c->policy.rule_count-i-1)*sizeof(*r));
            memset(&c->policy.rules[--c->policy.rule_count],0,sizeof(*r));
        }else ++i;
    }
    for(size_t i=0;i<c->policy.credential_count;) {
        skac_credential_t *credential=&c->policy.credentials[i];
        if(credential->key.keypad==keypad) {
            memmove(credential,credential+1,(c->policy.credential_count-i-1)*sizeof(*credential));
            memset(&c->policy.credentials[--c->policy.credential_count],0,sizeof(*credential));
        }else ++i;
    }
    c->keypads[slot].keypad=keypad;c->keypads[slot].generation=generation;
    if(slot==c->keypad_count)++c->keypad_count;
    if(c->keypad==keypad)c->pairing_generation=generation;
    ++c->revision;return SKAC_OK;
}
skac_result_t skac_access_apply(skac_access_t *c, const skac_access_policy_t *p, uint64_t expected)
{
    if (!c || !c->boot_id || c->revision != expected) return SKAC_CONFLICT;
    if (c->revision == UINT64_MAX) return SKAC_CAPACITY;
    skac_result_t result = skac_access_policy_validate(p);
    if (result != SKAC_OK) return result;
    for (size_t i = 0; i < p->credential_count; ++i)
        if (!bound(c,p->credentials[i].key.keypad,p->credentials[i].key.pairing_generation))
            return SKAC_CONFLICT;
    for(size_t i=0;i<p->rule_count;i++)
        if(p->rules[i].event_kind==SKAC_EVENT_LOCK &&
           !bound(c,p->rules[i].keypad,p->rules[i].pairing_generation))return SKAC_CONFLICT;
    c->policy = *p;
    ++c->revision;
    return SKAC_OK;
}
skac_result_t skac_access_rebind(skac_access_t *c, uint64_t keypad, uint64_t generation, uint64_t expected)
{
    if (!c || !c->boot_id || !keypad || !generation) return SKAC_INVALID;
    if (c->revision != expected) return SKAC_CONFLICT;
    if (c->revision == UINT64_MAX) return SKAC_CAPACITY;
    // Generation must advance even if keypad ID changes: no old slot resurrection.
    if (generation <= c->pairing_generation) return SKAC_CONFLICT;
    memset(&c->policy, 0, sizeof(c->policy));
    c->keypad = keypad;
    c->pairing_generation = generation;
    memset(c->keypads,0,sizeof(c->keypads));c->keypad_count=1;
    c->keypads[0].keypad=keypad;c->keypads[0].generation=generation;
    ++c->revision;
    return SKAC_OK;
}
static skac_decision_t deny(skac_action_plan_t *out, skac_decision_t reason)
{
    if (out) out->decision = reason;
    return reason;
}
static skac_decision_t evaluate(skac_access_t *c, const skac_verified_event_t *envelope,
                                    skac_action_plan_t *out, bool native)
{
    if (!out) return SKAC_DENY_INVALID;
    memset(out, 0, sizeof(*out));
    out->decision = SKAC_DENY_INVALID;
    if (!c || !envelope || !c->boot_id) return out->decision;
    const skac_event_data_t *e = &envelope->data;
    out->event_id = e->id;
    out->policy_revision = c->revision;
    out->hardware_generation = c->policy.hardware_generation;
    if (envelope->assurance != SKAC_INTERNAL_AUTHENTICATED_FRESH &&
        !(native && envelope->assurance == SKAC_INTERNAL_LIMITED_NATIVE))
        return deny(out, SKAC_DENY_UNVERIFIED);
    if (!e->id.boot || !e->id.sequence || !e->session_generation ||
        (e->kind != SKAC_EVENT_CREDENTIAL && e->kind != SKAC_EVENT_LOCK) ||
        (e->kind == SKAC_EVENT_CREDENTIAL && !method_valid(e->credential.method)) ||
        (e->kind == SKAC_EVENT_LOCK && (e->credential.method != SKAC_METHOD_NONE || e->credential.device_reference)))
        return deny(out, SKAC_DENY_INVALID);
    if (!bound(c,e->credential.keypad,e->credential.pairing_generation))
        return deny(out, SKAC_DENY_WRONG_DEVICE);
    if (e->id.boot != c->boot_id || e->id.sequence <= c->last_sequence ||
        e->monotonic_ms < c->last_monotonic_ms)
        return deny(out, SKAC_DENY_STALE_EVENT);
    // Consume ALL internally verified ingress events, including denials; a later
    // policy edit must never turn an old unknown/disabled event into an action.
    c->last_sequence = e->id.sequence;
    c->last_monotonic_ms = e->monotonic_ms;
    if (e->kind == SKAC_EVENT_CREDENTIAL) {
        const skac_credential_t *credential = NULL;
        for (size_t i = 0; i < c->policy.credential_count; ++i)
            if (key_equal(&e->credential, &c->policy.credentials[i].key)) {
                credential = &c->policy.credentials[i];
                break;
            }
        if (!credential) return deny(out, SKAC_DENY_UNKNOWN_CREDENTIAL);
        out->credential_id = credential->id;
        if (!credential->enabled) return deny(out, SKAC_DENY_DISABLED_CREDENTIAL);
    }
    uint8_t matches[SKAC_MAX_RULES];
    size_t count = 0;
    for (size_t i = 0; i < c->policy.rule_count; ++i) {
        const skac_rule_t *r = &c->policy.rules[i];
        if (!r->enabled || r->event_kind != e->kind || r->credential_id != out->credential_id) continue;
        if(r->event_kind==SKAC_EVENT_LOCK && (r->keypad!=e->credential.keypad ||
           r->pairing_generation!=e->credential.pairing_generation))continue;
        size_t place = count;
        while (place) {
            const skac_rule_t *prev = &c->policy.rules[matches[place - 1]];
            if (prev->priority < r->priority || (prev->priority == r->priority && prev->id < r->id)) break;
            matches[place] = matches[place - 1];
            --place;
        }
        matches[place] = (uint8_t)i;
        ++count;
    }
    for (size_t i = 0; i < count; ++i) {
        const skac_rule_t *r = &c->policy.rules[matches[i]];
        for (size_t a = 0; a < r->action_count; ++a) {
            const skac_action_t *action = action_by_id(&c->policy, r->action_ids[a]);
            if(action->disabled)continue;
            // Validation bounds the total actions for this selector independently
            // of stored rule count; no concurrent policy mutation is permitted.
            out->actions[out->count++] = (skac_planned_action_t){.rule_id = r->id, .action = *action};
        }
    }
    return deny(out, out->count ? SKAC_DECISION_ALLOW : SKAC_DENY_NO_RULE);
}

skac_decision_t skac_access_evaluate(skac_access_t *c,const skac_verified_event_t *event,skac_action_plan_t *out)
{return evaluate(c,event,out,false);}
skac_decision_t skac_access_evaluate_native(skac_access_t *c,const skac_verified_event_t *event,skac_action_plan_t *out)
{return evaluate(c,event,out,true);}
