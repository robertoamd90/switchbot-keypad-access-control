// SPDX-License-Identifier: GPL-3.0-only
// Current-format golden (SKAP v9, ADR-042/ADR-045): in-memory records may
// change, the written bytes may not. The digests were recorded from the SKAP v9
// encoder and are replaced only on purpose, together with the format. The
// current ones come from the v0.1.0-beta.6 encoder run on these fixtures.
#include "maximum_profile.h"
#include "access_persist.h"
#include <stdio.h>

static uint64_t fnv1a(const uint8_t *data, size_t size)
{
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < size; i++) h = (h ^ data[i]) * UINT64_C(0x100000001b3);
    return h;
}

// Unused and partly filled profile slots, credentials without a profile, a
// suspended keypad, Default access off with a kept filter, a Lock credential
// at the largest wire generation and JSON-escaped MQTT.
static void varied_profile(access_settings_t *s)
{
    maximum_profile(s, SKAC_TARGET_ESP32);
    s->devices[3].generation = UINT32_MAX;
    s->devices[1].suspended = true;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++) {
        skac_credential_t *c = &s->core.policy.credentials[i];
        if (c->key.keypad == s->devices[3].id) c->key.pairing_generation = UINT32_MAX;
        c->profile = i % 5u ? (uint8_t)(i % 8u + 1u) : 0;
        c->enabled = i % 7u != 0;
    }
    for (size_t i = 8; i < SKAC_PROFILES; i++) memset(&s->core.policy.profiles[i], 0, sizeof(skac_profile_t));
    for (size_t i = 0; i < 8; i++) {
        skac_profile_t *p = &s->core.policy.profiles[i];
        p->schedule = 0;
        p->conditions = 0;
        p->action_count = (uint8_t)(i % (SKAC_RULE_ACTIONS + 1u));
        for (size_t j = p->action_count; j < SKAC_RULE_ACTIONS; j++) p->action_ids[j] = 0;
    }
    s->core.policy.defaults[0].profile = 0;
    s->core.policy.defaults[1].methods = SKAC_METHOD_BIT(SKAC_METHOD_FINGERPRINT);
    memset(&s->core.policy.defaults[2], 0, sizeof(skac_default_access_t));
    for (size_t i = 2; i < SKAC_MAX_ACTIONS; i += 3)
        s->core.policy.actions[i].escape_mode = SKAC_ESCAPE_JSON;
}

// The longest payload written before payloads could leave the action record
// (v0.1.0-beta.6): these profiles must keep their exact bytes.
static void legacy_payloads(access_settings_t *s)
{
    for (size_t i = 0; i < s->core.policy.action_count; i++) {
        const bool mqtt = s->core.policy.actions[i].kind == SKAC_ACTION_MQTT;
        char *payload = access_mqtt_payload_init(&s->actions[i], mqtt ? 95u : 0u);
        assert(payload && s->actions[i].payload_is_external == mqtt);
        if (mqtt) memset(payload, 'p', 95u);
    }
}

// Text HTTP details.
static void http_profile(access_settings_t *s)
{
    maximum_profile(s, SKAC_TARGET_ESP32);
    legacy_payloads(s);
    access_action_release(SKAC_ACTION_MQTT, &s->actions[3]);
    s->core.policy.actions[3].kind = SKAC_ACTION_HTTP;
    s->core.policy.actions[3].escape_mode = SKAC_ESCAPE_TEXT;
    assert(access_http_pack(&s->actions[3], ACCESS_HTTP_POST, 3000,
                            "https://example.invalid/hook", "", "{\"door\":1}"));
}

// Every schedule field at its widest, scheduled profiles, single-use
// credentials (Lock included) and all three conditions.
static void schedule_profile(access_settings_t *s)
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
    for (size_t i = 0; i < p->credential_count; i++)
        p->credentials[i].single_use = i % 3u == 0;
    for (size_t i = 0; i < SKAC_PROFILES; i++) {
        skac_profile_t *profile = &p->profiles[i];
        if (!profile->name[0]) continue;
        profile->schedule = (uint8_t)(i % (SKAC_SCHEDULES + 1u));
        for (size_t j = 0; j < profile->action_count; j++)
            profile->conditions |= (uint8_t)(((i + j) % 3u) << (2u * j));
    }
}

static void same_policy(const skac_access_policy_t *a, const skac_access_policy_t *b)
{
    assert(!memcmp(a->profiles, b->profiles, sizeof(a->profiles)));
    assert(!memcmp(a->defaults, b->defaults, sizeof(a->defaults)));
    assert(a->credential_count == b->credential_count);
    for (size_t i = 0; i < a->credential_count; i++)
        assert(a->credentials[i].profile == b->credentials[i].profile &&
               a->credentials[i].enabled == b->credentials[i].enabled &&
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
    assert(access_settings_validate(&source) == SKAC_OK);
    assert(access_persist_encode(&source, first, sizeof(first), &size));
    assert(first[4] == 9u);
    const uint64_t digest = fnv1a(first, size);
    printf("%s v9 %zu B fnv1a=0x%016llx\n", name, size, (unsigned long long)digest);
    fflush(stdout);
    assert(digest == expected);
    assert(access_persist_decode(first, size, source.hardware.target, &restored));
    same_policy(&source.core.policy, &restored.core.policy);
    assert(restored.device_count == source.device_count);
    for (size_t i = 0; i < source.device_count; i++)
        assert(restored.devices[i].suspended == source.devices[i].suspended);
    assert(access_persist_encode(&restored, second, sizeof(second), &again));
    assert(again == size && !memcmp(first, second, size));
    access_settings_release(&restored);
}

int main(void)
{
    maximum_profile(&source, SKAC_TARGET_ESP32);
    legacy_payloads(&source);
    check("maximum", UINT64_C(0xb09369d249318b9e));
    access_settings_release(&source);
    varied_profile(&source);
    legacy_payloads(&source);
    check("varied", UINT64_C(0xc087b1130c8e97c2));
    access_settings_release(&source);
    http_profile(&source);
    check("http", UINT64_C(0x4ed0b3a66a0b43e7));
    access_settings_release(&source);
    schedule_profile(&source);
    legacy_payloads(&source);
    check("schedules", UINT64_C(0xaac0cf31c5f94d96));
    // The widest profile still fits the unchanged 24 KiB cap.
    size_t size = 0;
    assert(access_persist_encode(&source, first, sizeof(first), &size) && size <= ACCESS_PERSIST_MAX);
    access_settings_release(&source);
    return 0;
}
