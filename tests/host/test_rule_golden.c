// SPDX-License-Identifier: GPL-3.0-only
// Current-format golden (SKAP v6, ADR-042): in-memory records may change, the
// written bytes may not. The digests were recorded from the Phase B encoder and
// are replaced only on purpose, together with the format.
#include "maximum_profile.h"
#include "access_persist.h"
#include <stdio.h>

static uint64_t fnv1a(const uint8_t *data, size_t size)
{
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < size; i++) h = (h ^ data[i]) * UINT64_C(0x100000001b3);
    return h;
}

// Nonzero, mixed priorities, disabled rules, a Lock rule at the largest wire
// generation and JSON-escaped MQTT (v5).
static void varied_profile(access_settings_t *s)
{
    maximum_profile(s, SKAC_TARGET_ESP32);
    s->devices[3].generation = UINT32_MAX;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++)
        if (s->core.policy.credentials[i].key.keypad == s->devices[3].id)
            s->core.policy.credentials[i].key.pairing_generation = UINT32_MAX;
    for (size_t i = 0; i < SKAC_MAX_RULES; i++) {
        skac_rule_t *r = &s->core.policy.rules[i];
        r->priority = (uint16_t)((i * 7919u) & 0xffffu);
        r->enabled = i % 5u != 0;
        r->action_count = (uint8_t)(1u + i % SKAC_RULE_ACTIONS);
        for (size_t j = r->action_count; j < SKAC_RULE_ACTIONS; j++) r->action_ids[j] = 0;
        if (r->event_kind == SKAC_EVENT_LOCK && r->keypad == s->devices[3].id)
            r->pairing_generation = UINT32_MAX;
    }
    for (size_t i = 2; i < SKAC_MAX_ACTIONS; i += 3)
        s->core.policy.actions[i].escape_mode = SKAC_ESCAPE_JSON;
}

// Text HTTP details.
static void http_profile(access_settings_t *s)
{
    maximum_profile(s, SKAC_TARGET_ESP32);
    s->core.policy.actions[3].kind = SKAC_ACTION_HTTP;
    s->core.policy.actions[3].escape_mode = SKAC_ESCAPE_TEXT;
    assert(access_http_pack(&s->actions[3], ACCESS_HTTP_POST, 3000,
                            "https://example.invalid/hook", "", "{\"door\":1}"));
}

// Every Phase B field at its widest: full schedules, scheduled and single-use
// credentials, all three conditions.
static void phase_b_profile(access_settings_t *s)
{
    varied_profile(s);
    skac_access_policy_t *p = &s->core.policy;
    for (size_t i = 0; i < SKAC_SCHEDULES; i++) {
        skac_schedule_t *x = &p->schedules[i];
        memset(x->name, 'A' + (int)i, SKAC_SCHEDULE_NAME_SIZE - 1u);
        x->window_count = SKAC_SCHEDULE_WINDOWS;
        for (size_t w = 0; w < SKAC_SCHEDULE_WINDOWS; w++)
            x->windows[w] = (skac_window_t){.days = (uint8_t)(0x7fu >> w), .start = (uint16_t)(60u * w),
                                            .end = (uint16_t)(w == 3u ? 30u : 1439u - w)};
    }
    for (size_t i = 0; i < p->credential_count; i++) {
        p->credentials[i].schedule = (uint8_t)(i % (SKAC_SCHEDULES + 1u));
        p->credentials[i].single_use = i % 3u == 0;
    }
    for (size_t i = 0; i < p->rule_count; i++) {
        skac_rule_t *rule = &p->rules[i];
        rule->conditions = 0;
        if (rule->event_kind != SKAC_EVENT_LOCK)
            for (size_t j = 0; j < rule->action_count; j++)
                rule->conditions |= (uint8_t)(((i + j) % 3u) << (2u * j));
    }
}

static void same_rules(const skac_access_policy_t *a, const skac_access_policy_t *b)
{
    assert(a->rule_count == b->rule_count);
    for (size_t i = 0; i < a->rule_count; i++) {
        const skac_rule_t *x = &a->rules[i], *y = &b->rules[i];
        assert(x->id == y->id && x->priority == y->priority && x->enabled == y->enabled &&
               x->event_kind == y->event_kind && x->credential_id == y->credential_id &&
               x->keypad == y->keypad && x->pairing_generation == y->pairing_generation &&
               x->action_count == y->action_count && x->conditions == y->conditions);
        for (size_t j = 0; j < x->action_count; j++) assert(x->action_ids[j] == y->action_ids[j]);
    }
    assert(a->credential_count == b->credential_count);
    for (size_t i = 0; i < a->credential_count; i++)
        assert(a->credentials[i].schedule == b->credentials[i].schedule &&
               a->credentials[i].single_use == b->credentials[i].single_use);
    for (size_t i = 0; i < SKAC_SCHEDULES; i++) {
        const skac_schedule_t *x = &a->schedules[i], *y = &b->schedules[i];
        assert(x->window_count == y->window_count && !strcmp(x->name, y->name));
        for (size_t w = 0; w < x->window_count; w++)
            assert(x->windows[w].days == y->windows[w].days && x->windows[w].start == y->windows[w].start &&
                   x->windows[w].end == y->windows[w].end);
    }
}

static uint8_t first[ACCESS_PERSIST_MAX], second[ACCESS_PERSIST_MAX];
static access_settings_t source, restored;

static void check(const char *name, uint64_t expected)
{
    size_t size = 0, again = 0;
    assert(access_persist_encode(&source, first, sizeof(first), &size));
    assert(first[4] == 6u);
    const uint64_t digest = fnv1a(first, size);
    printf("%s v6 %zu B fnv1a=0x%016llx\n", name, size, (unsigned long long)digest);
    assert(digest == expected);
    assert(access_persist_decode(first, size, source.hardware.target, &restored));
    same_rules(&source.core.policy, &restored.core.policy);
    assert(access_persist_encode(&restored, second, sizeof(second), &again));
    assert(again == size && !memcmp(first, second, size));
    access_settings_release(&restored);
}

int main(void)
{
    maximum_profile(&source, SKAC_TARGET_ESP32);
    check("maximum", UINT64_C(0xf29c30e42c7089a3));
    varied_profile(&source);
    check("varied", UINT64_C(0xc4784b4ae367db30));
    access_settings_release(&source);
    http_profile(&source);
    check("http", UINT64_C(0x4101b158741ea8d3));
    access_settings_release(&source);
    phase_b_profile(&source);
    check("phase-b", UINT64_C(0xa5680168f83250ad));
    // The widest profile still fits the unchanged 24 KiB cap.
    size_t size = 0;
    assert(access_persist_encode(&source, first, sizeof(first), &size) && size <= ACCESS_PERSIST_MAX);
    access_settings_release(&source);
    return 0;
}
