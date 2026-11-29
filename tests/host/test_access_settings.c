// SPDX-License-Identifier: GPL-3.0-only
// Public synthetic identities/configuration only. No device captures or secrets.
#include "access_settings.h"
#include "skac_event_internal.h"
#include "skac_executor.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
static access_settings_t settings, copy;
static skac_access_t core;
static unsigned writes, publishes;
static bool level;
static bool output(void *p, uint8_t index, bool active)
{
    (void)p;
    assert(index == 0);
    ++writes;
    level = active;
    return true;
}
static bool publish(void *p, uint16_t ref, skac_event_id_t event, uint64_t rev)
{
    (void)p;
    (void)event;
    (void)rev;
    assert(ref == 2);
    ++publishes;
    return false;
}
static skac_result_t edit(const char *body)
{
    cJSON *json = cJSON_Parse(body);
    assert(json);
    const char *error = NULL;
    skac_result_t result = access_settings_edit(&settings, json, &error);
    assert(error);
    cJSON_Delete(json);
    return result;
}
static void roundtrip(void)
{
    cJSON *json = access_settings_export(&settings);
    assert(json);
    char *wire = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    assert(wire && strlen(wire) < ACCESS_STATE_MAX);
    json = cJSON_Parse(wire);
    assert(access_settings_restore(json, SKAC_TARGET_ESP32C3, &copy) == SKAC_OK);
    assert(copy.revision == settings.revision &&
           copy.hardware.generation == settings.hardware.generation);
    assert(copy.hardware.led_gpio == settings.hardware.led_gpio &&
           copy.hardware.led_active_low == settings.hardware.led_active_low &&
           copy.hardware.button_gpio == settings.hardware.button_gpio &&
           copy.hardware.button_active_low == settings.hardware.button_active_low);
    assert(copy.core.policy.credential_count == settings.core.policy.credential_count &&
           copy.core.policy.rule_count == settings.core.policy.rule_count);
    assert(!memcmp(copy.actions, settings.actions, sizeof(copy.actions)));
    assert(copy.device_count==settings.device_count);
    for(size_t i=0;i<settings.device_count;i++){assert(copy.devices[i].id==settings.devices[i].id && copy.devices[i].generation==settings.devices[i].generation);assert(!strcmp(copy.devices[i].lock_name,settings.devices[i].lock_name));}
    cJSON_Delete(json);
    cJSON_free(wire);
}
static skac_result_t edit_error(const char *body, const char **error_out)
{
    cJSON *json = cJSON_Parse(body);
    assert(json);
    const char *error = NULL;
    skac_result_t result = access_settings_edit(&settings, json, &error);
    assert(error);
    if (error_out)
        *error_out = error;
    cJSON_Delete(json);
    return result;
}
static void test_delete_operations(void)
{
    const access_settings_t original = settings;
    const uint64_t keypad1 = UINT64_C(0xc00000000001), keypad2 = UINT64_C(0xc00000000002);
    const uint32_t generation = settings.hardware.generation;
    assert(edit("{\"op\":\"output\",\"index\":1,\"name\":\"Secondary\",\"gpio\":10,\"mode\":\"state\",\"active_low\":false,\"pulse_ms\":0}") == SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":1,\"name\":\"Open test gate\",\"kind\":\"on\",\"output\":1}") == SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Unused action\",\"kind\":\"on\",\"output\":1}") == SKAC_OK);
    const uint32_t output_generation = settings.hardware.generation;
    assert(edit("{\"op\":\"delete_output\",\"index\":0}") == SKAC_OK);
    assert(settings.hardware.output_count == 1 && settings.hardware.outputs[0].gpio == 10);
    assert(settings.hardware.generation == output_generation + 1 &&
           settings.core.policy.hardware_generation == settings.hardware.generation &&
           settings.core.policy.output_count == 1 &&
           settings.core.policy.output_modes[0] == SKAC_OUTPUT_STATE);
    assert(settings.core.policy.actions[0].output_index == 0 &&
           settings.core.policy.actions[2].output_index == 0);
    roundtrip();
    const char *error = NULL;
    assert(edit_error("{\"op\":\"delete_output\",\"index\":0}", &error) == SKAC_CONFLICT);
    assert(strstr(error, "action") && settings.hardware.output_count == 1);

    const size_t rules_before = settings.core.policy.rule_count;
    const size_t credentials_before = settings.core.policy.credential_count;
    assert(edit("{\"op\":\"delete_credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":4}") == SKAC_OK);
    assert(settings.core.policy.credential_count == credentials_before - 1 &&
           settings.core.policy.rule_count == rules_before - 1);
    // Repeating deletion also handles a discovered reference with no saved map.
    assert(edit("{\"op\":\"delete_credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":4}")==SKAC_OK);
    assert(settings.core.policy.credential_count==credentials_before-1 && settings.core.policy.rule_count==rules_before-1);
    bool retained_other = false, retained_lock = false;
    for (size_t i = 0; i < settings.core.policy.credential_count; i++) {
        const skac_credential_key_t *key = &settings.core.policy.credentials[i].key;
        assert(!(key->keypad == keypad1 && key->method == SKAC_METHOD_FINGERPRINT));
        if (key->keypad == keypad2 && key->method == SKAC_METHOD_FINGERPRINT && key->device_reference == 4)
            retained_other = true;
    }
    for (size_t i = 0; i < settings.core.policy.rule_count; i++)
        if (settings.core.policy.rules[i].event_kind == SKAC_EVENT_LOCK &&
            settings.core.policy.rules[i].keypad == keypad1)
            retained_lock = true;
    assert(retained_other && retained_lock);
    assert(edit("{\"op\":\"delete_credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0}") == SKAC_OK);
    assert(settings.devices[0].lock_name[0] == 0);
    for (size_t i = 0; i < settings.core.policy.rule_count; i++)
        assert(!(settings.core.policy.rules[i].event_kind == SKAC_EVENT_LOCK &&
                 settings.core.policy.rules[i].keypad == keypad1));
    assert(access_settings_validate(&settings) == SKAC_OK);
    roundtrip();

    assert(edit_error("{\"op\":\"delete_template\"}", &error) == SKAC_CONFLICT);
    assert(strstr(error, "outputs") && settings.board.configured);

    settings = original;
    access_settings_init(&settings, SKAC_TARGET_ESP32C3);
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Temporary board\",\"gpio\":[3],\"reserved_gpio\":[],\"led\":{\"gpio\":3,\"active_low\":true}}") == SKAC_OK);
    const uint32_t template_generation = settings.hardware.generation;
    assert(edit("{\"op\":\"delete_template\"}") == SKAC_OK);
    assert(settings.hardware.led_gpio==SKAC_GPIO_UNUSED && !settings.board.configured && !settings.board.gpio && !settings.board.reserved_gpio &&
           settings.hardware.generation == template_generation + 1 &&
           settings.core.policy.hardware_generation == settings.hardware.generation);
    roundtrip();
    settings = original;
    assert(settings.hardware.generation >= generation);
}
static size_t allocation_count, allocation_failure;
static void *fail_allocation(size_t size)
{
    if (++allocation_count == allocation_failure)
        return NULL;
    return malloc(size);
}
static void test_export_allocation_failure(void)
{
    bool finished = false;
    for (size_t failure = 1; failure < 2000; failure++) {
        allocation_count = 0;
        allocation_failure = failure;
        cJSON_Hooks hooks = {.malloc_fn = fail_allocation, .free_fn = free};
        cJSON_InitHooks(&hooks);
        cJSON *json = access_settings_export(&settings);
        if (allocation_count < failure) {
            assert(json);
            cJSON_Delete(json);
            finished = true;
            cJSON_InitHooks(NULL);
            break;
        }
        assert(!json);
        cJSON_InitHooks(NULL);
    }
    assert(finished);
}
int main(void)
{
    assert(skac_label_valid("José — NFC", 48));
    assert(!skac_label_valid("\xc0\xaf", 3) && !skac_label_valid("\xed\xa0\x80", 4));
    access_settings_init(&settings, SKAC_TARGET_ESP32C3);
    // Generic firmware has no assumed board pins, even on a known chip.
    assert(settings.hardware.led_gpio == SKAC_GPIO_UNUSED &&
           settings.hardware.button_gpio == SKAC_GPIO_UNUSED &&
           !settings.hardware.button_active_low);
    copy=settings;
    assert(edit("{\"op\":\"output\",\"index\":0,\"name\":\"No board\",\"gpio\":3,\"mode\":\"pulse\",\"active_low\":false,\"pulse_ms\":1000}")!=SKAC_OK);
    settings=copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1]}")==SKAC_OK);
    assert(edit("{\"op\":\"peripherals\",\"led_gpio\":10}")==SKAC_UNSUPPORTED);
    const uint64_t initial_generation = settings.hardware.generation;
    const uint32_t initial_revision = settings.revision;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":10,\"active_low\":true},\"button\":null}") == SKAC_OK);
    assert(settings.hardware.led_gpio == 10 && settings.hardware.led_active_low &&
           settings.hardware.button_gpio == SKAC_GPIO_UNUSED &&
           settings.hardware.generation == initial_generation + 1u &&
           settings.revision == initial_revision + 1u);
    copy = settings;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":-2,\"active_low\":false},\"button\":null}") != SKAC_OK);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":10.5,\"active_low\":false},\"button\":null}") != SKAC_OK);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":10,\"active_low\":\"true\"},\"button\":null}") != SKAC_OK);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":4,\"active_low\":false},\"button\":null}") == SKAC_CONFLICT);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":1,\"active_low\":false},\"button\":null}") == SKAC_CONFLICT);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":10,\"active_low\":false},\"button\":{\"gpio\":10,\"active_low\":false}}") != SKAC_OK);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":null,\"button\":null}") == SKAC_OK);
    assert(settings.hardware.led_gpio == SKAC_GPIO_UNUSED && !settings.hardware.led_active_low);
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":10,\"active_low\":true},\"button\":null}") == SKAC_OK);
    settings.device_count = 2;
    settings.devices[0] = (access_device_t){.id = UINT64_C(0xc00000000001), .generation = 1};
    settings.devices[1] = (access_device_t){.id = UINT64_C(0xc00000000002), .generation = 2};
    assert(edit("{\"op\":\"output\",\"index\":0,\"name\":\"Test "
                "relay\",\"gpio\":3,\"mode\":\"pulse\",\"active_low\":true,\"pulse_ms\":1000}") ==
           SKAC_OK);
    copy = settings;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":3,\"active_low\":false},\"button\":null}") != SKAC_OK);
    settings = copy;
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Open test "
                "gate\",\"kind\":\"pulse\",\"output\":0}") == SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Notify\",\"kind\":\"mqtt\",\"topic\":"
                "\"public/test/access\",\"payload\":\"recognized\"}") == SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,"
                "\"method\":\"Fingerprint\",\"reference\":4,\"name\":\"Public "
                "finger\",\"enabled\":true,\"actions\":[1,2]}") == SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:02\",\"generation\":2,"
                "\"method\":\"Fingerprint\",\"reference\":4,\"name\":\"Other "
                "person\",\"enabled\":false,\"actions\":[1]}") == SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,"
                "\"method\":\"Lock\",\"reference\":0,\"name\":\"Test lock "
                "button\",\"enabled\":true,\"actions\":[1]}") == SKAC_OK);
    copy = settings;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":null,\"button\":null}") == SKAC_OK);
    assert(settings.core.policy.credentials[0].enabled && settings.core.policy.rules[0].enabled);
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":{\"gpio\":10,\"active_low\":true},\"button\":null}") == SKAC_OK);
    assert(settings.core.policy.credentials[0].enabled && settings.core.policy.rules[0].enabled);
    cJSON *peripheral_snapshot = access_settings_export(&settings);
    assert(peripheral_snapshot);
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board A\",\"gpio\":[0,1,3,10],\"reserved_gpio\":[1],\"led\":null,\"button\":null}") == SKAC_OK);
    cJSON *peripheral_restore = cJSON_CreateObject();
    assert(peripheral_restore && cJSON_AddStringToObject(peripheral_restore, "op", "restore") &&
           cJSON_AddItemToObject(peripheral_restore, "snapshot", peripheral_snapshot));
    const char *peripheral_error = NULL;
    assert(access_settings_edit(&settings, peripheral_restore, &peripheral_error) == SKAC_OK);
    assert(settings.hardware.led_gpio == 10 && settings.hardware.led_active_low &&
           settings.core.policy.credentials[0].enabled && settings.core.policy.rules[0].enabled);
    cJSON_Delete(peripheral_restore);
    settings = copy;
    copy = settings;
    assert(edit("{\"op\":\"output\",\"index\":0,\"name\":\"Test relay\",\"gpio\":3,\"mode\":\"pulse\",\"active_low\":false,\"pulse_ms\":1000}") == SKAC_OK);
    assert(!settings.core.policy.credentials[0].enabled && !settings.core.policy.rules[0].enabled);
    settings = copy;
    settings.hardware.led_gpio = SKAC_GPIO_UNUSED;
    settings.hardware.led_active_low = false;
    test_delete_operations();
    roundtrip();
    test_export_allocation_failure();
    assert(skac_access_init(&core, 1, settings.devices[0].id, 1) == SKAC_OK);
    assert(skac_access_bind_keypad(&core, settings.devices[1].id, 2, 0) == SKAC_OK);
    assert(skac_access_apply(&core, &settings.core.policy, 1) == SKAC_OK);
    skac_executor_t executor;
    assert(skac_executor_init(&executor, 1) == SKAC_OK);
    const skac_hardware_policy_t hardware = {.target = SKAC_TARGET_ESP32C3,
                                             .valid_gpio_mask = UINT64_C(0x3fffff),
                                             .output_gpio_mask = UINT64_C(0x3fffff),
                                             .module_declared_mask = 8,
                                             .module_confirmed = true};
    const skac_action_providers_t providers = {.write_output = output, .enqueue_mqtt = publish};
    assert(skac_executor_configure(&executor, &settings.hardware, &hardware, core.revision,
                                   &providers) == SKAC_OK &&
           !level && writes == 1);
    assert(skac_executor_arm(&executor) == SKAC_OK);
    skac_verified_event_t event = {
        .data = {.id = {1, 1},
                 .credential = {settings.devices[0].id, 1, SKAC_METHOD_FINGERPRINT, 4},
                 .kind = SKAC_EVENT_CREDENTIAL,
                 .session_generation = 1,
                 .monotonic_ms = 100},
        .assurance = SKAC_INTERNAL_LIMITED_NATIVE};
    skac_action_plan_t plan;
    assert(skac_access_evaluate(&core, &event, &plan) == SKAC_DENY_UNVERIFIED && plan.count == 0);
    event.assurance = SKAC_INTERNAL_REJECTED;
    assert(skac_access_evaluate_native(&core, &event, &plan) == SKAC_DENY_UNVERIFIED &&
           plan.count == 0);
    event.assurance = SKAC_INTERNAL_UNVERIFIED;
    assert(skac_access_evaluate_native(&core, &event, &plan) == SKAC_DENY_UNVERIFIED &&
           plan.count == 0);
    event.assurance = SKAC_INTERNAL_LIMITED_NATIVE;
    assert(skac_access_evaluate_native(&core, &event, &plan) == SKAC_DECISION_ALLOW &&
           plan.count == 2);
    skac_execution_report_t report;
    assert(skac_executor_submit(&executor, &plan, 100, &report) == SKAC_OK && level &&
           publishes == 1 && report.outcomes[1] == SKAC_ACTION_MQTT_DROPPED);
    assert(skac_access_evaluate_native(&core, &event, &plan) == SKAC_DENY_STALE_EVENT &&
           plan.count == 0);
    assert(skac_executor_tick(&executor, 1099) == SKAC_OK && level);
    assert(skac_executor_tick(&executor, 1100) == SKAC_OK && !level);
    const unsigned effects = writes;
    event.data.id.sequence = 2;
    event.data.monotonic_ms = 1101;
    event.data.credential.keypad = settings.devices[1].id;
    event.data.credential.pairing_generation = 2;
    assert(skac_access_evaluate_native(&core, &event, &plan) == SKAC_DENY_DISABLED_CREDENTIAL &&
           plan.count == 0 && writes == effects);
    event.data.id.sequence = 3;
    event.data.credential.device_reference = 99;
    assert(skac_access_evaluate_native(&core, &event, &plan) == SKAC_DENY_UNKNOWN_CREDENTIAL &&
           plan.count == 0 && writes == effects);
    copy = settings;
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:03\",\"generation\":1,"
                "\"method\":\"Fingerprint\",\"reference\":4,\"name\":\"Unknown\",\"enabled\":true,"
                "\"actions\":[1]}") == SKAC_INVALID);
    settings = copy;
    assert(edit("{\"op\":\"output\",\"index\":1,\"name\":\"Duplicate\",\"gpio\":3,\"mode\":"
                "\"pulse\",\"active_low\":false,\"pulse_ms\":1000}") == SKAC_INVALID);
    settings = copy;
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,"
                "\"method\":\"Fingerprint\",\"reference\":4,\"name\":\"Bad "
                "actions\",\"enabled\":true,\"actions\":[1,1]}") == SKAC_CONFLICT);
    settings = copy;
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Invalid "
                "topic\",\"kind\":\"mqtt\",\"topic\":\"public/#\",\"payload\":\"fixture\"}") ==
           SKAC_INVALID);
    settings = copy;
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Invalid "
                "mode\",\"kind\":\"on\",\"output\":0}") == SKAC_CONFLICT);
    settings = copy;
    assert(edit("{\"op\":\"delete_action\",\"id\":1}") == SKAC_CONFLICT);
    settings = copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32\",\"name\":\"Wrong chip\",\"gpio\":[3],\"reserved_gpio\":[]}")==SKAC_INVALID);
    settings=copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Duplicate pin\",\"gpio\":[3,3],\"reserved_gpio\":[]}")==SKAC_INVALID);
    settings=copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Excluded assigned pin\",\"gpio\":[0,1],\"reserved_gpio\":[]}")==SKAC_CONFLICT);
    settings=copy;
    settings.hardware.led_gpio = 10;
    settings.hardware.led_active_low = true;
    copy = settings;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Excluded peripheral pin\",\"gpio\":[3],\"reserved_gpio\":[]}")==SKAC_OK);
    assert(settings.hardware.led_gpio==SKAC_GPIO_UNUSED); // omission removes the role
    settings=copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Reserved assigned pin\",\"gpio\":[3],\"reserved_gpio\":[3]}")==SKAC_CONFLICT);
    settings=copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Action in board\",\"gpio\":[3],\"reserved_gpio\":[],\"outputs\":[]}")==SKAC_INVALID);
    settings=copy;
    assert(edit("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Public board B\",\"gpio\":[3,10],\"reserved_gpio\":[]}")==SKAC_OK);
    assert(settings.hardware.output_count==1 && settings.hardware.outputs[0].pulse_ms==1000);
    assert(settings.core.policy.action_count==copy.core.policy.action_count);
    assert(settings.board.gpio==((UINT64_C(1)<<3)|(UINT64_C(1)<<10)));
    roundtrip();
    cJSON *legacy=access_settings_export(&settings);assert(legacy);
    cJSON_DeleteItemFromObjectCaseSensitive(legacy,"peripherals");
    assert(access_settings_restore(legacy,SKAC_TARGET_ESP32C3,&copy)==SKAC_OK);
    assert(copy.hardware.led_gpio==SKAC_GPIO_UNUSED && copy.hardware.button_gpio==SKAC_GPIO_UNUSED);
    cJSON *old_board=cJSON_GetObjectItemCaseSensitive(legacy,"board");
    cJSON_DeleteItemFromObjectCaseSensitive(old_board,"led");
    cJSON_DeleteItemFromObjectCaseSensitive(old_board,"button");
    cJSON *old_roles=cJSON_AddObjectToObject(legacy,"peripherals");assert(old_roles);
    cJSON_AddNumberToObject(old_roles,"led_gpio",10);cJSON_AddBoolToObject(old_roles,"led_active_low",true);
    cJSON_AddNumberToObject(old_roles,"button_gpio",-1);cJSON_AddBoolToObject(old_roles,"button_active_low",false);
    assert(access_settings_restore(legacy,SKAC_TARGET_ESP32C3,&copy)==SKAC_OK && copy.hardware.led_gpio==10);
    cJSON_AddNullToObject(old_board,"led");
    assert(access_settings_restore(legacy,SKAC_TARGET_ESP32C3,&copy)==SKAC_CORRUPT);
    cJSON_Delete(legacy);
    legacy=access_settings_export(&settings);assert(legacy);
    cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(legacy,"schema"),1);
    cJSON_DeleteItemFromObjectCaseSensitive(legacy,"board");
    cJSON_DeleteItemFromObjectCaseSensitive(legacy,"peripherals");
    assert(access_settings_restore(legacy,SKAC_TARGET_ESP32C3,&copy)==SKAC_OK);
    assert(copy.board.configured && copy.board.gpio==(UINT64_C(1)<<3));
    assert(copy.hardware.output_count==1 && copy.core.policy.credential_count==settings.core.policy.credential_count);
    cJSON_Delete(legacy);
    cJSON *saved = access_settings_export(&settings);
    assert(saved);
    const uint32_t previous_revision = settings.revision;
    assert(edit("{\"op\":\"reset\"}") == SKAC_OK);
    assert(settings.device_count == 2 && settings.hardware.output_count == 0 &&
           settings.hardware.led_gpio == SKAC_GPIO_UNUSED &&
           settings.hardware.button_gpio == SKAC_GPIO_UNUSED &&
           settings.core.policy.credential_count == 0 && settings.core.policy.action_count == 0 &&
           settings.revision == previous_revision + 1);
    cJSON *restore = cJSON_CreateObject();
    cJSON_AddStringToObject(restore, "op", "restore");
    cJSON_AddItemToObject(restore, "snapshot", saved);
    const char *restore_error = NULL;
    assert(access_settings_edit(&settings, restore, &restore_error) == SKAC_OK);
    assert(settings.hardware.output_count == 1 && settings.core.policy.credential_count == 2 &&
           settings.core.policy.action_count == 2 && !settings.core.policy.credentials[0].enabled);
    cJSON_Delete(restore);
    roundtrip();
    access_settings_t before_partial_restore = settings;
    cJSON *partial = access_settings_export(&settings);
    assert(partial);
    cJSON_DeleteItemFromArray(cJSON_GetObjectItemCaseSensitive(partial, "devices"), 1);
    cJSON *partial_credentials = cJSON_GetObjectItemCaseSensitive(partial, "credentials");
    for (int i = cJSON_GetArraySize(partial_credentials) - 1; i >= 0; --i) {
        const cJSON *credential = cJSON_GetArrayItem(partial_credentials, i);
        const cJSON *keypad = cJSON_GetObjectItemCaseSensitive(credential, "keypad");
        if (keypad && cJSON_IsString(keypad) && !strcmp(keypad->valuestring, "C0:00:00:00:00:02"))
            cJSON_DeleteItemFromArray(partial_credentials, i);
    }
    cJSON *partial_request = cJSON_CreateObject();
    assert(partial_request && cJSON_AddStringToObject(partial_request, "op", "restore") &&
           cJSON_AddItemToObject(partial_request, "snapshot", partial));
    const char *partial_error = NULL;
    assert(access_settings_edit(&settings, partial_request, &partial_error) == SKAC_CONFLICT);
    assert(partial_error && strstr(partial_error, "retain every currently associated keypad") &&
           !memcmp(&settings, &before_partial_restore, sizeof(settings)));
    cJSON_Delete(partial_request);
    cJSON *json = access_settings_export(&settings);
    cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(json, "schema"), 99);
    assert(access_settings_restore(json, SKAC_TARGET_ESP32C3, &copy) == SKAC_CORRUPT);
    cJSON_Delete(json);
    // Native removal is source-scoped, frees capacity, preserves shared outputs/actions,
    // and does not allow an old access export to restore a removed association.
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:02\",\"generation\":2,\"method\":\"Lock\",\"reference\":0,\"name\":\"Other lock button\",\"enabled\":true,\"actions\":[2]}")==SKAC_OK);
    copy=settings;
    const uint32_t before_forget=settings.revision;
    assert(access_settings_forget(&settings,UINT64_C(0xc00000000001))==SKAC_OK);
    assert(settings.revision==before_forget+1 && settings.device_count==1);
    assert(settings.devices[0].id==UINT64_C(0xc00000000002));
    assert(settings.hardware.output_count==copy.hardware.output_count);
    assert(settings.core.policy.action_count==copy.core.policy.action_count);
    assert(!memcmp(settings.actions,copy.actions,sizeof(settings.actions)));
    for(size_t i=0;i<settings.core.policy.credential_count;i++)assert(settings.core.policy.credentials[i].key.keypad!=UINT64_C(0xc00000000001));
    for(size_t i=0;i<settings.core.policy.rule_count;i++)assert(settings.core.policy.rules[i].keypad!=UINT64_C(0xc00000000001));
    assert(access_settings_validate(&settings)==SKAC_OK);
    cJSON *remaining=access_settings_export(&settings);assert(remaining);
    const cJSON *entries=cJSON_GetObjectItemCaseSensitive(remaining,"credentials"),*entry=NULL;
    bool kept_lock=false;
    cJSON_ArrayForEach(entry,entries)if(!strcmp(cJSON_GetObjectItemCaseSensitive(entry,"method")->valuestring,"Lock")) {
        assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(entry,"enabled")));
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(entry,"name")->valuestring,"Other lock button"));
        assert(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(entry,"actions"),0)->valuedouble==2);kept_lock=true;
    }
    assert(kept_lock);cJSON_Delete(remaining);

    cJSON *old=access_settings_export(&copy),*request=cJSON_CreateObject();
    cJSON_AddStringToObject(request,"op","restore");cJSON_AddItemToObject(request,"snapshot",old);
    const char *error=NULL;assert(access_settings_edit(&settings,request,&error)!=SKAC_OK);cJSON_Delete(request);
    settings=copy;
    assert(access_settings_forget(&settings,UINT64_C(0xc00000000002))==SKAC_OK);
    assert(settings.device_count==1 && settings.devices[0].id==UINT64_C(0xc00000000001));
    assert(settings.core.policy.credential_count>=1 && settings.core.policy.rule_count>=1);
    roundtrip();
    assert(access_settings_forget(&settings,UINT64_C(0xc00000000001))==SKAC_OK);
    assert(settings.device_count==0 && settings.core.policy.credential_count==0 && settings.core.policy.rule_count==0);
    roundtrip();
    puts("PASS persistent local settings, scoped credentials/Lock, multiple actions, explicit "
         "native admission, denied inputs without effects, MQTT failure independent of pulse "
         "deadline");
    return 0;
}
