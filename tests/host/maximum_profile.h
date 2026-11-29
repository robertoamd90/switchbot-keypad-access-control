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
        fill(settings->devices[i].lock_name, sizeof(settings->devices[i].lock_name), 'L');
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
    settings->core.policy.actions[SKAC_MAX_ACTIONS - 1u].disabled = true;

    settings->core.policy.credential_count = SKAC_MAX_CREDENTIALS;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++) {
        const size_t device = i / (SKAC_MAX_CREDENTIALS / SKAC_MAX_KEYPADS);
        const uint32_t reference = (uint32_t)(i % SKAC_MAX_ACTIONS);
        settings->core.policy.credentials[i] = (skac_credential_t){
            .id = (uint32_t)i + 1u,
            .key = {settings->devices[device].id, settings->devices[device].generation,
                    SKAC_METHOD_PIN, reference},
            .enabled = true,
        };
        fill(settings->core.policy.credentials[i].label,
             sizeof(settings->core.policy.credentials[i].label), 'C');
    }

    settings->core.policy.rule_count = SKAC_MAX_RULES;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++) {
        skac_rule_t *rule = &settings->core.policy.rules[i];
        rule->id = (uint32_t)i + 1u;
        rule->priority = UINT16_MAX;
        rule->enabled = true;
        rule->event_kind = SKAC_EVENT_CREDENTIAL;
        rule->credential_id = (uint32_t)i + 1u;
        rule->action_count = SKAC_RULE_ACTIONS;
        for (size_t j = 0; j < SKAC_RULE_ACTIONS; j++)
            rule->action_ids[j] = (uint32_t)((i + j) % SKAC_MAX_ACTIONS) + 1u;
    }
    for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++) {
        skac_rule_t *rule = &settings->core.policy.rules[SKAC_MAX_CREDENTIALS + i];
        rule->id = UINT32_C(0x80000000) + (uint32_t)i;
        rule->priority = UINT16_MAX;
        rule->enabled = true;
        rule->event_kind = SKAC_EVENT_LOCK;
        rule->keypad = settings->devices[i].id;
        rule->pairing_generation = settings->devices[i].generation;
        rule->action_count = SKAC_RULE_ACTIONS;
        for (size_t j = 0; j < SKAC_RULE_ACTIONS; j++)
            rule->action_ids[j] = (uint32_t)((i + j) % SKAC_MAX_ACTIONS) + 1u;
    }

}
