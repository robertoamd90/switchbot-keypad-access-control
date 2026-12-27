// SPDX-License-Identifier: GPL-3.0-only
// Shared maximal public synthetic access profile for host tests.
#pragma once
#include "access_settings.h"
#include <assert.h>
#include <string.h>

static void fill(char *out, size_t capacity, char ch)
{
    assert(capacity > 1);
    memset(out, ch, capacity - 1);
    out[capacity - 1] = '\0';
}

static void maximum_profile(access_settings_t *settings, skac_target_t target)
{
    access_settings_init(settings, target);
    settings->board.configured = true;
    fill(settings->board.name, sizeof(settings->board.name), 'B');
    settings->board.gpio = UINT64_C(0xff) | (UINT64_C(1) << 23);
    settings->hardware.led_gpio = 23;
    settings->hardware.led_active_low = true;
    settings->hardware.button_gpio = SKAC_GPIO_UNUSED;
    settings->hardware.output_count = SKAC_MAX_OUTPUTS;
    settings->core.policy.output_count = SKAC_MAX_OUTPUTS;
    for (size_t i = 0; i < SKAC_MAX_OUTPUTS; i++) {
        settings->hardware.outputs[i] = (skac_output_t){
            .gpio = (int8_t)i,
        };
        fill(settings->hardware.outputs[i].name, sizeof(settings->hardware.outputs[i].name), 'O');
        settings->hardware.outputs[i].name[SKAC_OUTPUT_NAME_SIZE - 2u] = (char)('0' + i);
    }
    settings->hardware.outputs[0].disabled = true;
    settings->device_count = SKAC_MAX_KEYPADS;
    for (size_t i = 0; i < settings->device_count; i++) {
        settings->devices[i].id = UINT64_C(0xc00000000001) + i;
        settings->devices[i].generation = (uint32_t)i + 1u;
    }

    settings->core.policy.action_count = SKAC_MAX_ACTIONS;
    for (size_t i = 0; i < SKAC_MAX_ACTIONS; i++) {
        settings->core.policy.actions[i] = (skac_action_t){
            .id = (uint32_t)i + 1u,
            .kind = SKAC_ACTION_MQTT,
            .mqtt_reference = (uint16_t)i + 1u,
        };
        fill(settings->actions[i].name, sizeof(settings->actions[i].name), 'A');
        fill(settings->actions[i].topic, sizeof(settings->actions[i].topic), 't');
        fill(settings->actions[i].payload, sizeof(settings->actions[i].payload), 'p');
    }
    settings->core.policy.actions[0].kind=SKAC_ACTION_PULSE;
    settings->core.policy.actions[0].output_index=0;
    settings->core.policy.actions[0].mqtt_reference=0;
    settings->core.policy.actions[0].pulse_ms=325;
    settings->core.policy.actions[1].kind=SKAC_ACTION_TOGGLE;
    settings->core.policy.actions[1].output_index=1;
    settings->core.policy.actions[1].mqtt_reference=0;
    for (size_t i = 0; i < 2u; i++) { // GPIO actions carry no MQTT fields
        memset(settings->actions[i].topic, 0, sizeof(settings->actions[i].topic));
        memset(settings->actions[i].payload, 0, sizeof(settings->actions[i].payload));
    }
    settings->core.policy.actions[SKAC_MAX_ACTIONS - 1u].disabled = true;

    // Full personal capacity, then one Lock button credential per keypad.
    settings->core.policy.credential_count = SKAC_MAX_CREDENTIALS;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++) {
        const bool lock = i >= SKAC_CREDENTIAL_CAPACITY;
        const size_t device = lock ? i - SKAC_CREDENTIAL_CAPACITY
                                   : i / (SKAC_CREDENTIAL_CAPACITY / SKAC_MAX_KEYPADS);
        const uint32_t reference = lock ? 0 : (uint32_t)(i % SKAC_MAX_ACTIONS);
        settings->core.policy.credentials[i] = (skac_credential_t){
            .id = (uint32_t)i + 1u,
            .key = {settings->devices[device].id, settings->devices[device].generation,
                    lock ? SKAC_METHOD_NONE : SKAC_METHOD_PIN, reference},
            .enabled = true,
        };
        fill(settings->core.policy.credentials[i].label,
             sizeof(settings->core.policy.credentials[i].label), 'C');
    }

    // Every profile slot, full actions and a schedule; every credential and
    // every keypad's Default access reference one (ADR-045).
    settings->core.policy.schedules[0] = (skac_schedule_t){.window_count = 1,
        .windows = {{.days = 0x7f, .start = 0, .end = 1439}}};
    fill(settings->core.policy.schedules[0].name, sizeof(settings->core.policy.schedules[0].name), 'S');
    for (size_t i = 0; i < SKAC_PROFILES; i++) {
        skac_profile_t *profile = &settings->core.policy.profiles[i];
        fill(profile->name, sizeof(profile->name), 'P');
        profile->name[SKAC_PROFILE_NAME_SIZE - 3u] = (char)('a' + i);
        profile->schedule = 1;
        profile->action_count = SKAC_RULE_ACTIONS;
        profile->conditions = 0x24; // ok, ko, always, ok
        for (size_t j = 0; j < SKAC_RULE_ACTIONS; j++)
            profile->action_ids[j] = (uint32_t)((i + j) % SKAC_MAX_ACTIONS) + 1u;
    }
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++)
        settings->core.policy.credentials[i].profile = (uint8_t)(i % SKAC_PROFILES + 1u);
    for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++)
        settings->core.policy.defaults[i] = (skac_default_access_t){
            settings->devices[i].id, (uint8_t)(i + 1u), SKAC_DEFAULT_METHODS};
}
