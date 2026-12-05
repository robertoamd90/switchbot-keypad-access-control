// SPDX-License-Identifier: GPL-3.0-only
// B2b preparation: how the current firmware (SKAP v1-v5 reader, JSON schema <= 4)
// treats Phase B profiles. Runs against unchanged production code. When B2b lands,
// the v6 expectations here flip to "accepted" and the reference bytes become the
// encoder's golden output.
#include "maximum_profile.h"
#include "access_persist.h"
#include "skap_v6_reference.h"
#include "cJSON.h"
#include <stdio.h>

static uint64_t fnv1a(const uint8_t *data, size_t size)
{
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < size; i++) h = (h ^ data[i]) * UINT64_C(0x100000001b3);
    return h;
}

static uint8_t v5[ACCESS_PERSIST_MAX], v6[ACCESS_PERSIST_MAX + 1024u];
static access_settings_t source, out;
static skap_v6_rule_t rules[SKAC_MAX_RULES];

static void assert_rejected(const uint8_t *data, size_t size)
{
    // Fill the destination first: a rejected decode must leave an empty policy.
    maximum_profile(&out, SKAC_TARGET_ESP32);
    access_settings_release(&out);
    assert(!access_persist_decode(data, size, SKAC_TARGET_ESP32, &out));
    assert(out.revision == 0 && out.device_count == 0 && out.hardware.output_count == 0);
    assert(out.core.policy.action_count == 0 && out.core.policy.credential_count == 0 &&
           out.core.policy.rule_count == 0);
    access_settings_release(&out);
}

// Every schedule full, every rule scheduled or not, conditions on every slot.
static size_t full_v6(size_t v5_size)
{
    skap_v6_schedule_t schedules[SKAP_V6_SCHEDULES];
    memset(schedules, 0, sizeof(schedules));
    for (size_t i = 0; i < SKAP_V6_SCHEDULES; i++) {
        schedules[i].id = (uint8_t)(i + 1u);
        memset(schedules[i].name, 'S' + (int)i, SKAP_V6_NAME_MAX);
        schedules[i].window_count = SKAP_V6_WINDOWS;
        for (size_t w = 0; w < SKAP_V6_WINDOWS; w++)
            schedules[i].windows[w] = (skap_v6_window_t){
                .days = (uint8_t)(0x7fu >> w), .start = (uint16_t)(480u + 60u * w),
                .end = (uint16_t)(w == 3u ? 120u : 1020u + 60u * w)}; // last window crosses midnight
    }
    const skac_access_policy_t *p = &source.core.policy;
    for (size_t i = 0; i < p->rule_count; i++) {
        rules[i].schedule = (uint8_t)(i % 5u);
        rules[i].conditions = 0;
        for (size_t j = 0; j < p->rules[i].action_count; j++)
            rules[i].conditions |= (uint8_t)(((i + j) % 3u) << (2u * j));
    }
    return skap_v6_from_v5(v5, v5_size, v6, sizeof(v6), schedules, SKAP_V6_SCHEDULES, rules, p->rule_count);
}

static void test_binary(void)
{
    maximum_profile(&source, SKAC_TARGET_ESP32);
    source.core.policy.actions[2].escape_mode = SKAC_ESCAPE_JSON; // v5
    size_t size = 0;
    assert(access_persist_encode(&source, v5, sizeof(v5), &size) && v5[4] == 5u);
    assert(access_persist_decode(v5, size, SKAC_TARGET_ESP32, &out));
    access_settings_release(&out);

    const size_t full = full_v6(size);
    const uint64_t digest = fnv1a(v6, full);
    printf("v5 %zu B, reference v6 %zu B (+%zu), cap %u B, margin %zu B, fnv1a=0x%016llx\n",
           size, full, full - size, ACCESS_PERSIST_MAX, ACCESS_PERSIST_MAX - full,
           (unsigned long long)digest);
    assert(full - size == SKAP_V6_EXTENSION_MAX(SKAC_MAX_RULES));
    assert(full <= ACCESS_PERSIST_MAX); // ESP32 worst case fits the unchanged 24 KiB cap
    assert(digest == UINT64_C(0xdde613a7f9540454)); // freezes the proposed v6 layout
    assert_rejected(v6, full); // rollback: a v5 reader refuses v6 cleanly

    // Minimal v6 (no schedule, every condition OK) is still refused by version.
    memset(rules, 0, sizeof(rules));
    const size_t minimal = skap_v6_from_v5(v5, size, v6, sizeof(v6), NULL, 0, rules,
                                           source.core.policy.rule_count);
    assert_rejected(v6, minimal);

    // A v5 header with the extension appended is refused: trailing bytes are
    // never ignored, so no reader can drop Phase B restrictions silently.
    v6[4] = 5u;
    (void)skap_v6_put_crc(v6, full - 4u);
    assert_rejected(v6, full);

    // Unknown versions with a valid CRC.
    const uint8_t versions[] = {0u, 7u, 255u};
    for (size_t i = 0; i < sizeof(versions); i++) {
        memcpy(v6, v5, size);
        v6[4] = versions[i];
        (void)skap_v6_put_crc(v6, size - 4u);
        assert_rejected(v6, size);
    }
    access_settings_release(&source);
}

// Readable JSON backups: the schema cap is the only guard against a newer export.
static void test_json(void)
{
    maximum_profile(&source, SKAC_TARGET_ESP32);
    cJSON *json = access_settings_export(&source);
    assert(json && cJSON_GetObjectItemCaseSensitive(json, "schema")->valueint == 4);
    assert(access_settings_restore(json, SKAC_TARGET_ESP32, &out) == SKAC_OK); // control
    access_settings_release(&out);

    // Unknown top-level members are ignored by the schema-4 reader. Phase B
    // restrictions must therefore never be exported under schema 4.
    cJSON_AddItemToObject(json, "schedules", cJSON_CreateArray());
    assert(access_settings_restore(json, SKAC_TARGET_ESP32, &out) == SKAC_OK);
    access_settings_release(&out);

    cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(json, "schema"), 5);
    assert(access_settings_restore(json, SKAC_TARGET_ESP32, &out) != SKAC_OK);
    access_settings_release(&out);
    cJSON_Delete(json);
    access_settings_release(&source);
}

int main(void)
{
    test_binary();
    test_json();
    return 0;
}
