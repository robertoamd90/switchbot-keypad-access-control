// SPDX-License-Identifier: GPL-3.0-only
#include "access_settings.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
static const cJSON *field(const cJSON *o, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(o, key);
}
static bool number(const cJSON *o, const char *key, uint32_t max, uint32_t *out)
{
    const cJSON *v = field(o, key);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble) || v->valuedouble < 0 ||
        v->valuedouble > max || floor(v->valuedouble) != v->valuedouble)
        return false;
    *out = (uint32_t)v->valuedouble;
    return true;
}
static bool gpio_selection(const cJSON *o, const char *key, int8_t *out)
{
    const cJSON *value = field(o, key);
    if (!cJSON_IsNumber(value) || !isfinite(value->valuedouble) ||
        value->valuedouble < -1 || value->valuedouble > 63 ||
        floor(value->valuedouble) != value->valuedouble)
        return false;
    *out = (int8_t)value->valuedouble;
    return true;
}
static bool text(const cJSON *o, const char *key, char *out, size_t size, bool required)
{
    const cJSON *v = field(o, key);
    if (!cJSON_IsString(v) || strlen(v->valuestring) >= size || (required && !v->valuestring[0]))
        return false;
    for (const unsigned char *p = (const unsigned char *)v->valuestring; *p; p++)
        if (*p < 32 || *p == 127)
            return false;
    snprintf(out, size, "%s", v->valuestring);
    return true;
}
bool access_device_id(const char *s, uint64_t *out)
{
    if (!s || strlen(s) != 17 || !out)
        return false;
    uint64_t value = 0;
    for (size_t i = 0; i < 17; i++) {
        if (i % 3 == 2) {
            if (s[i] != ':')
                return false;
            continue;
        }
        const char c = s[i];
        unsigned n;
        if (c >= '0' && c <= '9')
            n = (unsigned)(c - '0');
        else if (c >= 'A' && c <= 'F')
            n = (unsigned)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f')
            n = (unsigned)(c - 'a' + 10);
        else
            return false;
        value = (value << 4) | n;
    }
    if (!value)
        return false;
    *out = value;
    return true;
}
void access_device_text(uint64_t id, char out[18])
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)((id >> 40) & 255),
             (unsigned)((id >> 32) & 255), (unsigned)((id >> 24) & 255),
             (unsigned)((id >> 16) & 255), (unsigned)((id >> 8) & 255), (unsigned)(id & 255));
}
void access_settings_init(access_settings_t *s, skac_target_t target)
{
    memset(s, 0, sizeof(*s));
    s->revision = 1;
    skac_config_defaults(target, &s->hardware);
    s->hardware.generation = 1;
    s->core.policy.hardware_generation = 1;
}
static const access_device_t *device(const access_settings_t *s, uint64_t id, uint32_t gen)
{
    for (size_t i = 0; i < s->device_count; i++)
        if (s->devices[i].id == id && s->devices[i].generation == gen)
            return &s->devices[i];
    return NULL;
}
static bool gpio_mask(const cJSON *array, uint64_t *mask)
{
    if (!cJSON_IsArray(array) || cJSON_GetArraySize(array)>64) return false;
    *mask=0;
    const cJSON *pin;
    cJSON_ArrayForEach(pin,array) {
        if (!cJSON_IsNumber(pin) || !isfinite(pin->valuedouble) ||
            pin->valuedouble<0 || pin->valuedouble>63 || floor(pin->valuedouble)!=pin->valuedouble)
            return false;
        const uint64_t bit=UINT64_C(1)<<(unsigned)pin->valuedouble;
        if (*mask&bit) return false;
        *mask|=bit;
    }
    return true;
}
static bool board_read(const cJSON *o, skac_target_t target, access_board_t *board)
{
    uint32_t schema;
    const cJSON *chip=field(o,"target");
    const char *expected=target==SKAC_TARGET_ESP32?"esp32":"esp32c3";
    memset(board,0,sizeof(*board));
    const cJSON *member;
    cJSON_ArrayForEach(member,o) {
        const char *key=member->string;
        if (!key || (strcmp(key,"schema") && strcmp(key,"target") && strcmp(key,"name") &&
            strcmp(key,"gpio") && strcmp(key,"reserved_gpio") && strcmp(key,"op") && strcmp(key,"revision")))return false;
    }
    if (!number(o,"schema",2,&schema) || schema!=2 || !cJSON_IsString(chip) ||
        strcmp(chip->valuestring,expected) || !text(o,"name",board->name,sizeof(board->name),true) ||
        !gpio_mask(field(o,"gpio"),&board->gpio) ||
        !gpio_mask(field(o,"reserved_gpio"),&board->reserved_gpio) ||
        field(o,"outputs") || field(o,"actions")) return false;
    board->configured=true;
    return true;
}
cJSON *access_board_export(const access_settings_t *s)
{
    if (!s->board.configured) return cJSON_CreateNull();
    cJSON *o=cJSON_CreateObject();
    if (!o) return NULL;
    if (!cJSON_AddNumberToObject(o,"schema",2) ||
        !cJSON_AddStringToObject(o,"target",s->hardware.target==SKAC_TARGET_ESP32?"esp32":"esp32c3") ||
        !cJSON_AddStringToObject(o,"name",s->board.name)) goto failed;
    cJSON *pins=cJSON_AddArrayToObject(o,"gpio"),*reserved=cJSON_AddArrayToObject(o,"reserved_gpio");
    if (!pins || !reserved) goto failed;
    for (unsigned i=0;i<64;i++) {
        if ((s->board.gpio&(UINT64_C(1)<<i)) && !cJSON_AddItemToArray(pins,cJSON_CreateNumber(i)))goto failed;
        if ((s->board.reserved_gpio&(UINT64_C(1)<<i)) && !cJSON_AddItemToArray(reserved,cJSON_CreateNumber(i)))goto failed;
    }
    return o;
failed:
    cJSON_Delete(o);return NULL;
}
skac_result_t access_settings_validate(const access_settings_t *s)
{
    if (!s || !s->revision || s->device_count > SKAC_MAX_KEYPADS ||
        skac_config_validate(&s->hardware) != SKAC_OK ||
        s->core.policy.hardware_generation != s->hardware.generation ||
        s->core.policy.output_count != s->hardware.output_count)
        return SKAC_INVALID;
    if ((s->board.configured && !skac_label_valid(s->board.name,sizeof(s->board.name))) ||
        (!s->board.configured && (s->board.gpio || s->board.reserved_gpio || s->hardware.output_count)))
        return SKAC_INVALID;
    const int system_pins[] = {s->hardware.led_gpio, s->hardware.button_gpio};
    for (size_t i = 0; i < 2; ++i) {
        const int pin = system_pins[i];
        if (pin == SKAC_GPIO_UNUSED)
            continue;
        if (!s->board.configured || !(s->board.gpio & (UINT64_C(1) << (unsigned)pin)) ||
            (s->board.reserved_gpio & (UINT64_C(1) << (unsigned)pin)))
            return SKAC_CONFLICT;
    }
    for (size_t i=0;i<s->hardware.output_count;i++) {
        const uint64_t bit=UINT64_C(1)<<(unsigned)s->hardware.outputs[i].gpio;
        if (!(s->board.gpio&bit) || (s->board.reserved_gpio&bit))return SKAC_CONFLICT;
    }
    for (size_t i = 0; i < s->device_count; i++) {
        if (!s->devices[i].id || !s->devices[i].generation ||
            !memchr(s->devices[i].lock_name, 0, ACCESS_LABEL_SIZE) ||
            (s->devices[i].lock_name[0] &&
             !skac_label_valid(s->devices[i].lock_name, ACCESS_LABEL_SIZE)))
            return SKAC_INVALID;
        for (size_t j = 0; j < i; j++)
            if (s->devices[j].id == s->devices[i].id)
                return SKAC_CONFLICT;
    }
    for (size_t i = 0; i < s->core.policy.output_count; i++)
        if (s->core.policy.output_modes[i] != s->hardware.outputs[i].mode)
            return SKAC_CONFLICT;
    for (size_t i = 0; i < s->core.policy.credential_count; i++)
        if (s->core.policy.credentials[i].id >= UINT32_C(0x80000000) ||
            s->core.policy.credentials[i].key.pairing_generation > UINT32_MAX ||
            !device(s, s->core.policy.credentials[i].key.keypad,
                    (uint32_t)s->core.policy.credentials[i].key.pairing_generation))
            return SKAC_CONFLICT;
    for (size_t i = 0; i < s->core.policy.action_count; i++) {
        const access_action_info_t *a = &s->actions[i];
        if (s->core.policy.actions[i].kind == SKAC_ACTION_MQTT &&
            s->core.policy.actions[i].mqtt_reference != i + 1u)
            return SKAC_INVALID;
        if (!skac_label_valid(a->name, sizeof(a->name)) ||
            !memchr(a->topic, 0, sizeof(a->topic)) || !memchr(a->payload, 0, sizeof(a->payload)))
            return SKAC_INVALID;
        if (s->core.policy.actions[i].kind == SKAC_ACTION_MQTT &&
            (!a->topic[0] || strchr(a->topic, '#') || strchr(a->topic, '+')))
            return SKAC_INVALID;
    }
    for (size_t i = 0; i < s->core.policy.rule_count; i++) {
        const skac_rule_t *rule = &s->core.policy.rules[i];
        if (rule->event_kind == SKAC_EVENT_CREDENTIAL) {
            if (rule->id != rule->credential_id)
                return SKAC_INVALID;
        } else if (rule->event_kind == SKAC_EVENT_LOCK) {
            if (rule->pairing_generation > UINT32_MAX)
                return SKAC_CONFLICT;
            size_t device_index = 0;
            while (device_index < s->device_count &&
                   (s->devices[device_index].id != rule->keypad ||
                    s->devices[device_index].generation != rule->pairing_generation))
                ++device_index;
            if (device_index == s->device_count)
                return SKAC_CONFLICT;
            if (rule->id != UINT32_C(0x80000000) + (uint32_t)device_index)
                return SKAC_INVALID;
        }
    }
    return skac_access_policy_validate(&s->core.policy);
}
static const char *kind_text(skac_action_kind_t kind)
{
    return kind == SKAC_ACTION_PULSE          ? "pulse"
           : kind == SKAC_ACTION_SET_ACTIVE   ? "on"
           : kind == SKAC_ACTION_SET_INACTIVE ? "off"
                                              : "mqtt";
}
static const char *method_text(skac_method_t method)
{
    return method == SKAC_METHOD_PIN           ? "PIN"
           : method == SKAC_METHOD_NFC         ? "NFC"
           : method == SKAC_METHOD_FINGERPRINT ? "Fingerprint"
                                               : "Lock";
}
static void remove_rule(access_settings_t *s, uint32_t id)
{
    for (size_t i = 0; i < s->core.policy.rule_count; i++)
        if (s->core.policy.rules[i].id == id) {
            memmove(&s->core.policy.rules[i], &s->core.policy.rules[i + 1],
                    (s->core.policy.rule_count - i - 1) * sizeof(skac_rule_t));
            memset(&s->core.policy.rules[--s->core.policy.rule_count], 0, sizeof(skac_rule_t));
            break;
        }
}
skac_result_t access_settings_forget(access_settings_t *s, uint64_t keypad)
{
    if (!s || !keypad || s->revision >= UINT32_MAX - 1)
        return SKAC_INVALID;
    // Rules must be removed before their referenced credentials are compacted.
    for (size_t i = 0; i < s->core.policy.rule_count;) {
        const skac_rule_t *rule = &s->core.policy.rules[i];
        bool affected = rule->event_kind == SKAC_EVENT_LOCK && rule->keypad == keypad;
        for (size_t j = 0; j < s->core.policy.credential_count; j++)
            if (s->core.policy.credentials[j].id == rule->credential_id &&
                s->core.policy.credentials[j].key.keypad == keypad)
                affected = true;
        if (affected) remove_rule(s, rule->id); else ++i;
    }
    for (size_t i = 0; i < s->core.policy.credential_count;)
        if (s->core.policy.credentials[i].key.keypad == keypad) {
            memmove(&s->core.policy.credentials[i], &s->core.policy.credentials[i + 1],
                    (s->core.policy.credential_count - i - 1) * sizeof(skac_credential_t));
            memset(&s->core.policy.credentials[--s->core.policy.credential_count], 0,
                   sizeof(skac_credential_t));
        } else ++i;
    for (size_t i = 0; i < s->device_count; i++)
        if (s->devices[i].id == keypad) {
            memmove(&s->devices[i], &s->devices[i + 1],
                    (s->device_count - i - 1) * sizeof(access_device_t));
            memset(&s->devices[--s->device_count], 0, sizeof(access_device_t));
            break;
        }
    // Lock rule IDs are encoded by device slot. Preserve the remaining
    // keypads' mappings when compacting the device table.
    for (size_t i = 0; i < s->core.policy.rule_count; i++) {
        skac_rule_t *rule = &s->core.policy.rules[i];
        if (rule->event_kind == SKAC_EVENT_LOCK)
            for (size_t j = 0; j < s->device_count; j++)
                if (s->devices[j].id == rule->keypad)
                    rule->id = UINT32_C(0x80000000) + (uint32_t)j;
    }
    const skac_result_t result = access_settings_validate(s);
    if (result == SKAC_OK) ++s->revision;
    return result;
}
static void invalidate_gpio_assignments(access_settings_t *s, int output_index)
{
    for (size_t i = 0; i < s->core.policy.rule_count; i++) {
        skac_rule_t *rule = &s->core.policy.rules[i];
        bool affected = false;
        for (size_t j = 0; j < rule->action_count; j++)
            for (size_t k = 0; k < s->core.policy.action_count; k++) {
                const skac_action_t *action = &s->core.policy.actions[k];
                if (action->id == rule->action_ids[j] && action->kind != SKAC_ACTION_MQTT &&
                    (output_index < 0 || action->output_index == output_index))
                    affected = true;
            }
        if (affected) {
            rule->enabled = false;
            for (size_t j = 0; j < s->core.policy.credential_count; j++)
                if (s->core.policy.credentials[j].id == rule->credential_id)
                    s->core.policy.credentials[j].enabled = false;
        }
    }
}
// Legacy JSON restore is the only edit requiring a second private profile.
// Keep it on the heap: a profile exceeds the native HTTP task's entire stack.
static skac_result_t restore_edit_profile(access_settings_t *settings, const cJSON *snapshot,
                                          const char **error)
{
    access_settings_t *restored = malloc(sizeof(*restored));
    if (!restored) {
        *error = "Not enough memory for JSON restore. Use a compact .skac backup.";
        return SKAC_CAPACITY;
    }
    skac_result_t result = access_settings_restore(snapshot, settings->hardware.target, restored);
    if (result != SKAC_OK) {
        *error = "Invalid or incompatible access configuration";
    } else if (restored->device_count != settings->device_count) {
        *error = "Configuration must retain every currently associated keypad.";
        result = SKAC_CONFLICT;
    } else {
        for (size_t i = 0; i < restored->device_count; ++i) {
            if (!device(settings, restored->devices[i].id, restored->devices[i].generation)) {
                *error = "Configuration references an unknown or re-paired keypad. Learn it again before restoring.";
                result = SKAC_CONFLICT;
                break;
            }
        }
    }
    if (result == SKAC_OK)
        *settings = *restored;
    free(restored);
    return result;
}
skac_result_t access_settings_edit(access_settings_t *s, const cJSON *o, const char **error)
{
    *error = "Invalid configuration";
    if (!s || !cJSON_IsObject(o) || s->revision >= UINT32_MAX - 1)
        return SKAC_INVALID;
    const cJSON *op = field(o, "op");
    if (!cJSON_IsString(op))
        return SKAC_INVALID;
    if (!strcmp(op->valuestring,"revoke_keypad")) {
        uint64_t id;uint32_t generation;const cJSON *keypad=field(o,"keypad");
        if(!cJSON_IsString(keypad)||!access_device_id(keypad->valuestring,&id)||!number(o,"generation",UINT32_MAX,&generation)||!device(s,id,generation))return SKAC_INVALID;
        for(size_t i=0;i<s->core.policy.credential_count;i++)if(s->core.policy.credentials[i].key.keypad==id)s->core.policy.credentials[i].enabled=false;
        for(size_t i=0;i<s->core.policy.rule_count;i++)if(s->core.policy.rules[i].event_kind==SKAC_EVENT_LOCK&&s->core.policy.rules[i].keypad==id)s->core.policy.rules[i].enabled=false;
        ++s->revision;return SKAC_OK;
    }
    if (!strcmp(op->valuestring, "reset") || !strcmp(op->valuestring, "restore")) {
        const uint32_t revision = s->revision;
        const uint64_t generation = s->hardware.generation;
        const skac_target_t target = s->hardware.target;
        const skac_config_t previous = s->hardware;
        access_device_t devices[SKAC_MAX_KEYPADS];
        const size_t count = s->device_count;
        memcpy(devices, s->devices, sizeof(devices));
        if (generation >= UINT32_MAX)
            return SKAC_CAPACITY;
        if (!strcmp(op->valuestring, "reset")) {
            access_settings_init(s, target);
            s->device_count = count;
            memcpy(s->devices, devices, sizeof(devices));
            for (size_t i = 0; i < count; i++)
                s->devices[i].lock_name[0] = 0;
        } else {
            const cJSON *snapshot = field(o, "snapshot");
            const skac_result_t restored_result = restore_edit_profile(s, snapshot, error);
            if (restored_result != SKAC_OK)
                return restored_result;
            bool rewired = previous.output_count != s->hardware.output_count;
            for (size_t i = 0; i < previous.output_count && i < s->hardware.output_count; i++)
                if (previous.outputs[i].gpio != s->hardware.outputs[i].gpio ||
                    previous.outputs[i].active_low != s->hardware.outputs[i].active_low ||
                    previous.outputs[i].mode != s->hardware.outputs[i].mode)
                    rewired = true;
            if (rewired)
                invalidate_gpio_assignments(s, -1);
        }
        s->revision = revision;
        s->hardware.generation = generation + 1;
        s->core.policy.hardware_generation = generation + 1;
    } else if (!strcmp(op->valuestring, "delete_output")) {
        uint32_t index;
        if (!number(o, "index", SKAC_MAX_OUTPUTS - 1, &index))
            return SKAC_INVALID;
        if (index >= s->hardware.output_count)
            return SKAC_NOT_FOUND;
        if (s->hardware.generation >= UINT32_MAX)
            return SKAC_CAPACITY;
        for (size_t i = 0; i < s->core.policy.action_count; i++)
            if (s->core.policy.actions[i].kind != SKAC_ACTION_MQTT &&
                s->core.policy.actions[i].output_index == index) {
                *error = "This output is assigned to an action. Reassign that action before deleting the output.";
                return SKAC_CONFLICT;
            }
        memmove(&s->hardware.outputs[index], &s->hardware.outputs[index + 1],
                (s->hardware.output_count - index - 1) * sizeof(skac_output_t));
        memset(&s->hardware.outputs[--s->hardware.output_count], 0, sizeof(skac_output_t));
        for (size_t i = 0; i < s->core.policy.action_count; i++) {
            skac_action_t *action = &s->core.policy.actions[i];
            if (action->kind != SKAC_ACTION_MQTT && action->output_index > index)
                --action->output_index;
        }
        s->core.policy.output_count = s->hardware.output_count;
        memmove(&s->core.policy.output_modes[index], &s->core.policy.output_modes[index + 1],
                (s->hardware.output_count - index) * sizeof(s->core.policy.output_modes[0]));
        memset(&s->core.policy.output_modes[s->hardware.output_count], 0,
               (SKAC_MAX_OUTPUTS - s->hardware.output_count) * sizeof(s->core.policy.output_modes[0]));
        ++s->hardware.generation;
        s->core.policy.hardware_generation = s->hardware.generation;
    } else if (!strcmp(op->valuestring, "delete_action")) {
        uint32_t id;
        if (!number(o, "id", UINT32_MAX, &id))
            return SKAC_INVALID;
        for (size_t i = 0; i < s->core.policy.rule_count; i++)
            for (size_t j = 0; j < s->core.policy.rules[i].action_count; j++)
                if (s->core.policy.rules[i].action_ids[j] == id) {
                    *error =
                        "This action is assigned to a credential. Unassign it before deleting.";
                    return SKAC_CONFLICT;
                }
        size_t index = s->core.policy.action_count;
        for (size_t i = 0; i < index; i++)
            if (s->core.policy.actions[i].id == id) {
                index = i;
                break;
            }
        if (index == s->core.policy.action_count)
            return SKAC_NOT_FOUND;
        memmove(&s->core.policy.actions[index], &s->core.policy.actions[index + 1],
                (s->core.policy.action_count - index - 1) * sizeof(skac_action_t));
        memmove(&s->actions[index], &s->actions[index + 1],
                (s->core.policy.action_count - index - 1) * sizeof(access_action_info_t));
        --s->core.policy.action_count;
        memset(&s->core.policy.actions[s->core.policy.action_count], 0, sizeof(skac_action_t));
        memset(&s->actions[s->core.policy.action_count], 0, sizeof(access_action_info_t));
        for (size_t i = 0; i < s->core.policy.action_count; i++)
            if (s->core.policy.actions[i].kind == SKAC_ACTION_MQTT)
                s->core.policy.actions[i].mqtt_reference = (uint16_t)(i + 1);
    } else if (!strcmp(op->valuestring, "delete_template")) {
        if (!s->board.configured)
            return SKAC_NOT_FOUND;
        if (s->hardware.led_gpio != SKAC_GPIO_UNUSED ||
            s->hardware.button_gpio != SKAC_GPIO_UNUSED) {
            *error = "Remove the LED and button pin assignments before deleting the board template.";
            return SKAC_CONFLICT;
        }
        if (s->hardware.output_count) {
            *error = "Remove all outputs before deleting the board template.";
            return SKAC_CONFLICT;
        }
        if (s->hardware.generation >= UINT32_MAX)
            return SKAC_CAPACITY;
        memset(&s->board, 0, sizeof(s->board));
        ++s->hardware.generation;
        s->core.policy.hardware_generation = s->hardware.generation;
    } else if (!strcmp(op->valuestring, "peripherals")) {
        int8_t led_gpio, button_gpio;
        const cJSON *led_active_low = field(o, "led_active_low");
        const cJSON *button_active_low = field(o, "button_active_low");
        if (!gpio_selection(o, "led_gpio", &led_gpio) ||
            !cJSON_IsBool(led_active_low) ||
            !gpio_selection(o, "button_gpio", &button_gpio) ||
            !cJSON_IsBool(button_active_low))
            return SKAC_INVALID;
        const int pins[] = {led_gpio, button_gpio};
        for (size_t i = 0; i < 2; ++i) {
            if (pins[i] == SKAC_GPIO_UNUSED)
                continue;
            const uint64_t bit = UINT64_C(1) << (unsigned)pins[i];
            if (!s->board.configured || !(s->board.gpio & bit)) {
                *error = "Choose LED and button pins exposed by the current board template.";
                return SKAC_CONFLICT;
            }
            if (s->board.reserved_gpio & bit) {
                *error = "The selected LED or button pin is reserved by the board template.";
                return SKAC_CONFLICT;
            }
        }
        if (s->hardware.generation == UINT32_MAX)
            return SKAC_CAPACITY;
        const bool changed = s->hardware.led_gpio != led_gpio ||
            s->hardware.led_active_low != cJSON_IsTrue(led_active_low) ||
            s->hardware.button_gpio != button_gpio ||
            s->hardware.button_active_low != cJSON_IsTrue(button_active_low);
        s->hardware.led_gpio = led_gpio;
        s->hardware.led_active_low = cJSON_IsTrue(led_active_low);
        s->hardware.button_gpio = button_gpio;
        s->hardware.button_active_low = cJSON_IsTrue(button_active_low);
        if (changed) {
            ++s->hardware.generation;
            s->core.policy.hardware_generation = s->hardware.generation;
        }
    } else if (!strcmp(op->valuestring, "template")) {
        access_board_t board;
        if (!board_read(o,s->hardware.target,&board)) {
            *error="Use a schema 2 board template with name, target, gpio and reserved_gpio; no outputs or actions.";
            return SKAC_INVALID;
        }
        if (s->hardware.generation == UINT32_MAX)
            return SKAC_CAPACITY;
        for(size_t i=0;i<s->hardware.output_count;i++) {
            const uint64_t bit=UINT64_C(1)<<(unsigned)s->hardware.outputs[i].gpio;
            if (!(board.gpio&bit) || (board.reserved_gpio&bit)) {
                *error="This template excludes an assigned output pin. Reassign that output before changing the board template.";
                return SKAC_CONFLICT;
            }
        }
        const int system_pins[] = {s->hardware.led_gpio, s->hardware.button_gpio};
        for (size_t i = 0; i < 2; ++i) {
            if (system_pins[i] == SKAC_GPIO_UNUSED)
                continue;
            const uint64_t bit = UINT64_C(1) << (unsigned)system_pins[i];
            if (!(board.gpio & bit) || (board.reserved_gpio & bit)) {
                *error = "This template excludes an assigned LED or button pin. Reassign that peripheral before changing the board template.";
                return SKAC_CONFLICT;
            }
        }
        s->board=board;
        invalidate_gpio_assignments(s, -1);
        ++s->hardware.generation;
        s->core.policy.hardware_generation = s->hardware.generation;
    } else if (!strcmp(op->valuestring, "output")) {
        uint32_t index, gpio, pulse;
        const cJSON *polarity = field(o, "active_low"), *mode = field(o, "mode");
        if (!number(o, "index", SKAC_MAX_OUTPUTS - 1, &index) || index > s->hardware.output_count ||
            !number(o, "gpio", 63, &gpio) || !number(o, "pulse_ms", SKAC_PULSE_MAX_MS, &pulse) ||
            !cJSON_IsBool(polarity) || !cJSON_IsString(mode))
            return SKAC_INVALID;
        skac_output_t output = {
            .gpio = (int8_t)gpio, .active_low = cJSON_IsTrue(polarity), .pulse_ms = pulse};
        const cJSON *enabled=field(o,"enabled");
        if(enabled&&!cJSON_IsBool(enabled))return SKAC_INVALID;
        output.disabled=enabled?!cJSON_IsTrue(enabled):(index<s->hardware.output_count?s->hardware.outputs[index].disabled:false);
        output.mode = !strcmp(mode->valuestring, "pulse")   ? SKAC_OUTPUT_PULSE
                      : !strcmp(mode->valuestring, "state") ? SKAC_OUTPUT_STATE
                                                            : 0;
        if (!text(o, "name", output.name, sizeof(output.name), true))
            return SKAC_INVALID;
        if (s->hardware.generation == UINT32_MAX)
            return SKAC_CAPACITY;
        if (index < s->hardware.output_count &&
            (output.gpio != s->hardware.outputs[index].gpio ||
             output.active_low != s->hardware.outputs[index].active_low))
            invalidate_gpio_assignments(s, (int)index);
        s->hardware.outputs[index] = output;
        if (index == s->hardware.output_count)
            ++s->hardware.output_count;
        ++s->hardware.generation;
        s->core.policy.hardware_generation = s->hardware.generation;
        s->core.policy.output_count = s->hardware.output_count;
        s->core.policy.output_modes[index] = output.mode;
    } else if (!strcmp(op->valuestring, "action")) {
        uint32_t id;
        if (!number(o, "id", UINT32_MAX - 1, &id))
            return SKAC_INVALID;
        size_t index = s->core.policy.action_count;
        for (size_t i = 0; i < s->core.policy.action_count; i++)
            if (s->core.policy.actions[i].id == id) {
                index = i;
                break;
            }
        if (id && index == s->core.policy.action_count)
            return SKAC_NOT_FOUND;
        if (index == SKAC_MAX_ACTIONS) {
            *error = "Action limit reached";
            return SKAC_CAPACITY;
        }
        skac_action_t action = {0};
        access_action_info_t info = {0};
        const cJSON *kind = field(o, "kind");
        if (!cJSON_IsString(kind) || !text(o, "name", info.name, sizeof(info.name), true))
            return SKAC_INVALID;
        const cJSON *enabled=field(o,"enabled");
        if(enabled&&!cJSON_IsBool(enabled))return SKAC_INVALID;
        action.disabled=enabled?!cJSON_IsTrue(enabled):(id?s->core.policy.actions[index].disabled:false);
        action.id = id;
        if (!id) {
            action.id = 1;
            for (size_t i = 0; i < s->core.policy.action_count; i++)
                if (s->core.policy.actions[i].id >= action.id)
                    action.id = s->core.policy.actions[i].id + 1;
        }
        if (!strcmp(kind->valuestring, "mqtt")) {
            action.kind = SKAC_ACTION_MQTT;
            action.mqtt_reference = (uint16_t)(index + 1);
            if (!text(o, "topic", info.topic, sizeof(info.topic), true) ||
                !text(o, "payload", info.payload, sizeof(info.payload), false))
                return SKAC_INVALID;
        } else {
            uint32_t output;
            if (!number(o, "output", SKAC_MAX_OUTPUTS - 1, &output))
                return SKAC_INVALID;
            action.output_index = (uint8_t)output;
            action.kind = !strcmp(kind->valuestring, "pulse") ? SKAC_ACTION_PULSE
                          : !strcmp(kind->valuestring, "on")  ? SKAC_ACTION_SET_ACTIVE
                          : !strcmp(kind->valuestring, "off") ? SKAC_ACTION_SET_INACTIVE
                                                              : 0;
        }
        s->core.policy.actions[index] = action;
        s->actions[index] = info;
        if (index == s->core.policy.action_count)
            ++s->core.policy.action_count;
    } else if (!strcmp(op->valuestring, "delete_credential")) {
        uint64_t id;
        uint32_t generation, reference;
        const cJSON *keypad = field(o, "keypad"), *method = field(o, "method");
        if (!cJSON_IsString(keypad) || !access_device_id(keypad->valuestring, &id) ||
            !number(o, "generation", UINT32_MAX, &generation) || !device(s, id, generation) ||
            !cJSON_IsString(method) || !number(o, "reference", UINT32_MAX, &reference))
            return SKAC_INVALID;
        const skac_method_t type = !strcmp(method->valuestring, "PIN") ? SKAC_METHOD_PIN
                                   : !strcmp(method->valuestring, "Fingerprint") ? SKAC_METHOD_FINGERPRINT
                                   : !strcmp(method->valuestring, "NFC") ? SKAC_METHOD_NFC
                                                                         : SKAC_METHOD_NONE;
        const bool lock = !strcmp(method->valuestring, "Lock");
        if ((type == SKAC_METHOD_NONE && !lock) || (lock && reference))
            return SKAC_INVALID;
        uint32_t credential_id = 0;
        if (lock) {
            size_t device_index = 0;
            while (device_index < s->device_count && s->devices[device_index].id != id)
                ++device_index;
            if (device_index == s->device_count)
                return SKAC_NOT_FOUND;
            const uint32_t rule_id = UINT32_C(0x80000000) + (uint32_t)device_index;
            remove_rule(s, rule_id);
            s->devices[device_index].lock_name[0] = 0;
        } else {
            size_t index = 0;
            while (index < s->core.policy.credential_count) {
                const skac_credential_key_t *key = &s->core.policy.credentials[index].key;
                if (key->keypad == id && key->pairing_generation == generation &&
                    key->method == type && key->device_reference == reference)
                    break;
                ++index;
            }
            if (index == s->core.policy.credential_count) {
                const skac_result_t valid=access_settings_validate(s);
                if(valid==SKAC_OK)++s->revision;
                return valid; // Also forget a discovered, not-yet-saved reference.
            }
            credential_id = s->core.policy.credentials[index].id;
            memmove(&s->core.policy.credentials[index], &s->core.policy.credentials[index + 1],
                    (s->core.policy.credential_count - index - 1) * sizeof(skac_credential_t));
            memset(&s->core.policy.credentials[--s->core.policy.credential_count], 0,
                   sizeof(skac_credential_t));
            for (size_t i = 0; i < s->core.policy.rule_count;)
                if (s->core.policy.rules[i].credential_id == credential_id)
                    remove_rule(s, s->core.policy.rules[i].id);
                else
                    ++i;
        }
    } else if (!strcmp(op->valuestring, "credential")) {
        uint64_t id;
        uint32_t generation, reference;
        const cJSON *keypad = field(o, "keypad"), *method = field(o, "method"),
                    *enabled = field(o, "enabled"), *actions = field(o, "actions");
        char name[ACCESS_LABEL_SIZE];
        if (!cJSON_IsString(keypad) || !access_device_id(keypad->valuestring, &id) ||
            !number(o, "generation", UINT32_MAX, &generation) || !device(s, id, generation) ||
            !cJSON_IsString(method) || !number(o, "reference", UINT32_MAX, &reference) ||
            !text(o, "name", name, sizeof(name), true) || !cJSON_IsBool(enabled) ||
            !cJSON_IsArray(actions) || cJSON_GetArraySize(actions) > (int)SKAC_RULE_ACTIONS)
            return SKAC_INVALID;
        skac_method_t type = !strcmp(method->valuestring, "PIN")           ? SKAC_METHOD_PIN
                             : !strcmp(method->valuestring, "Fingerprint") ? SKAC_METHOD_FINGERPRINT
                             : !strcmp(method->valuestring, "NFC")         ? SKAC_METHOD_NFC
                                                                           : SKAC_METHOD_NONE;
        const bool lock = !strcmp(method->valuestring, "Lock");
        if ((type == SKAC_METHOD_NONE && !lock) || (lock && reference))
            return SKAC_INVALID;
        uint32_t rule_id = 0, credential_id = 0;
        if (lock) {
            for (size_t i = 0; i < s->device_count; i++)
                if (s->devices[i].id == id) {
                    rule_id = UINT32_C(0x80000000) + (uint32_t)i;
                    snprintf(s->devices[i].lock_name, ACCESS_LABEL_SIZE, "%s", name);
                    break;
                }
        } else {
            size_t index = s->core.policy.credential_count;
            for (size_t i = 0; i < index; i++) {
                skac_credential_key_t *key = &s->core.policy.credentials[i].key;
                if (key->keypad == id && key->pairing_generation == generation &&
                    key->method == type && key->device_reference == reference) {
                    index = i;
                    break;
                }
            }
            if (index == SKAC_MAX_CREDENTIALS) {
                *error = "Credential limit reached";
                return SKAC_CAPACITY;
            }
            skac_credential_t *credential = &s->core.policy.credentials[index];
            if (index == s->core.policy.credential_count) {
                credential->id = 1;
                for (size_t i = 0; i < index; i++)
                    if (s->core.policy.credentials[i].id >= credential->id)
                        credential->id = s->core.policy.credentials[i].id + 1;
                ++s->core.policy.credential_count;
            }
            credential->key = (skac_credential_key_t){id, generation, type, reference};
            credential->enabled = cJSON_IsTrue(enabled);
            snprintf(credential->label, sizeof(credential->label), "%s", name);
            credential_id = credential->id;
            rule_id = credential_id;
        }
        remove_rule(s, rule_id);
        const int count = cJSON_GetArraySize(actions);
        if (count) {
            if (s->core.policy.rule_count == SKAC_MAX_RULES) {
                *error = "Rule limit reached";
                return SKAC_CAPACITY;
            }
            skac_rule_t rule = {.id = rule_id,
                                .enabled = cJSON_IsTrue(enabled),
                                .event_kind = lock ? SKAC_EVENT_LOCK : SKAC_EVENT_CREDENTIAL,
                                .credential_id = credential_id,
                                .action_count = (uint8_t)count};
            if (lock) {
                rule.keypad = id;
                rule.pairing_generation = generation;
            }
            for (int i = 0; i < count; i++) {
                const cJSON *a = cJSON_GetArrayItem(actions, i);
                if (!cJSON_IsNumber(a) || a->valuedouble < 1 || a->valuedouble >= UINT32_MAX ||
                    floor(a->valuedouble) != a->valuedouble)
                    return SKAC_INVALID;
                rule.action_ids[i] = (uint32_t)a->valuedouble;
            }
            s->core.policy.rules[s->core.policy.rule_count++] = rule;
        }
    } else
        return SKAC_UNSUPPORTED;
    skac_result_t result = access_settings_validate(s);
    if (result == SKAC_OK)
        ++s->revision;
    else
        *error = "Check GPIO conflicts, output mode and selected actions; use at most one action "
                 "per output";
    return result;
}
static bool rule_export(const access_settings_t *s, cJSON *o, uint32_t rule_id)
{
    cJSON *actions = cJSON_AddArrayToObject(o, "actions");
    if (!actions)
        return false;
    for (size_t i = 0; i < s->core.policy.rule_count; i++)
        if (s->core.policy.rules[i].id == rule_id)
            for (size_t j = 0; j < s->core.policy.rules[i].action_count; j++)
                if (!cJSON_AddItemToArray(
                        actions, cJSON_CreateNumber(s->core.policy.rules[i].action_ids[j])))
                    return false;
    return true;
}
cJSON *access_settings_export(const access_settings_t *s)
{
    cJSON *root = cJSON_CreateObject();
    if (!root)
        return NULL;
    if (!cJSON_AddNumberToObject(root, "schema", 2))
        goto failed;
    if (!cJSON_AddStringToObject(root, "target",
                                 s->hardware.target == SKAC_TARGET_ESP32 ? "esp32" : "esp32c3"))
        goto failed;
    if (!cJSON_AddNumberToObject(root, "revision", s->revision))
        goto failed;
    if (!cJSON_AddNumberToObject(root, "hardware_generation", (double)s->hardware.generation))
        goto failed;
    cJSON *board=access_board_export(s);
    if (!board)goto failed;
    if (!cJSON_AddItemToObject(root,"board",board)) {
        cJSON_Delete(board);goto failed;
    }
    cJSON *peripherals = cJSON_CreateObject();
    if (!peripherals ||
        !cJSON_AddNumberToObject(peripherals, "led_gpio", s->hardware.led_gpio) ||
        !cJSON_AddBoolToObject(peripherals, "led_active_low", s->hardware.led_active_low) ||
        !cJSON_AddNumberToObject(peripherals, "button_gpio", s->hardware.button_gpio) ||
        !cJSON_AddBoolToObject(peripherals, "button_active_low", s->hardware.button_active_low) ||
        !cJSON_AddItemToObject(root, "peripherals", peripherals)) {
        cJSON_Delete(peripherals);
        goto failed;
    }
    cJSON *devices = cJSON_AddArrayToObject(root, "devices"),
          *outputs = cJSON_AddArrayToObject(root, "outputs"),
          *actions = cJSON_AddArrayToObject(root, "actions"),
          *credentials = cJSON_AddArrayToObject(root, "credentials");
    if (!devices || !outputs || !actions || !credentials)
        goto failed;
    for (size_t i = 0; i < s->device_count; i++) {
        char id[18];
        access_device_text(s->devices[i].id, id);
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(devices, o);
        if (!cJSON_AddStringToObject(o, "id", id))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "generation", s->devices[i].generation))
            goto failed;
        if (!cJSON_AddStringToObject(o, "lock_name", s->devices[i].lock_name))
            goto failed;
        cJSON *lock = cJSON_CreateObject();
        if (!lock)
            goto failed;
        cJSON_AddItemToArray(credentials, lock);
        if (!cJSON_AddStringToObject(lock, "keypad", id))
            goto failed;
        if (!cJSON_AddNumberToObject(lock, "generation", s->devices[i].generation))
            goto failed;
        if (!cJSON_AddStringToObject(lock, "method", "Lock"))
            goto failed;
        if (!cJSON_AddNumberToObject(lock, "reference", 0))
            goto failed;
        if (!cJSON_AddStringToObject(
                lock, "name", s->devices[i].lock_name[0] ? s->devices[i].lock_name : "Lock button"))
            goto failed;
        bool enabled = false;
        for (size_t j = 0; j < s->core.policy.rule_count; j++)
            if (s->core.policy.rules[j].id == UINT32_C(0x80000000) + (uint32_t)i)
                enabled = s->core.policy.rules[j].enabled;
        if (!cJSON_AddBoolToObject(lock, "enabled", enabled))
            goto failed;
        if (!rule_export(s, lock, UINT32_C(0x80000000) + (uint32_t)i))
            goto failed;
    }
    for (size_t i = 0; i < s->hardware.output_count; i++) {
        const skac_output_t *v = &s->hardware.outputs[i];
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(outputs, o);
        if (!cJSON_AddNumberToObject(o, "index", (double)i))
            goto failed;
        if (!cJSON_AddStringToObject(o, "name", v->name))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "gpio", v->gpio))
            goto failed;
        if (!cJSON_AddBoolToObject(o,"enabled",!v->disabled))goto failed;
        if (!cJSON_AddBoolToObject(o, "active_low", v->active_low))
            goto failed;
        if (!cJSON_AddStringToObject(o, "mode", v->mode == SKAC_OUTPUT_PULSE ? "pulse" : "state"))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "pulse_ms", v->pulse_ms))
            goto failed;
    }
    for (size_t i = 0; i < s->core.policy.action_count; i++) {
        const skac_action_t *v = &s->core.policy.actions[i];
        const access_action_info_t *info = &s->actions[i];
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(actions, o);
        if (!cJSON_AddNumberToObject(o, "id", v->id))
            goto failed;
        if (!cJSON_AddStringToObject(o, "name", info->name))
            goto failed;
        if (!cJSON_AddBoolToObject(o,"enabled",!v->disabled))goto failed;
        if (!cJSON_AddStringToObject(o, "kind", kind_text(v->kind)))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "output", v->output_index))
            goto failed;
        if (!cJSON_AddStringToObject(o, "topic", info->topic))
            goto failed;
        if (!cJSON_AddStringToObject(o, "payload", info->payload))
            goto failed;
    }
    for (size_t i = 0; i < s->core.policy.credential_count; i++) {
        const skac_credential_t *v = &s->core.policy.credentials[i];
        char id[18];
        access_device_text(v->key.keypad, id);
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(credentials, o);
        if (!cJSON_AddStringToObject(o, "keypad", id))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "generation", (double)v->key.pairing_generation))
            goto failed;
        if (!cJSON_AddStringToObject(o, "method", method_text(v->key.method)))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "reference", v->key.device_reference))
            goto failed;
        if (!cJSON_AddStringToObject(o, "name", v->label))
            goto failed;
        if (!cJSON_AddBoolToObject(o, "enabled", v->enabled))
            goto failed;
        if (!rule_export(s, o, v->id))
            goto failed;
    }
    return root;
failed:
    cJSON_Delete(root);
    return NULL;
}
skac_result_t access_settings_restore(const cJSON *root, skac_target_t target, access_settings_t *s)
{
    uint32_t schema, revision, generation;
    if (!number(root, "schema", 2, &schema) || (schema != 1 && schema != 2) ||
        !number(root, "revision", UINT32_MAX - 1, &revision) || !revision ||
        !number(root, "hardware_generation", UINT32_MAX, &generation) || !generation)
        return SKAC_CORRUPT;
    const cJSON *chip = field(root, "target");
    if (!cJSON_IsString(chip) ||
        strcmp(chip->valuestring, target == SKAC_TARGET_ESP32 ? "esp32" : "esp32c3"))
        return SKAC_UNSUPPORTED;
    access_settings_init(s, target);
    if (schema==2) {
        const cJSON *board=field(root,"board");
        if (!board || (!cJSON_IsNull(board) && !board_read(board,target,&s->board)))return SKAC_CORRUPT;
    } else {
        // Preserve only previously assigned pins when reading the old relay
        // profile. Never infer a complete board or expand its exposed pins.
        const cJSON *outputs=field(root,"outputs"),*output;
        if (!cJSON_IsArray(outputs))return SKAC_CORRUPT;
        cJSON_ArrayForEach(output,outputs) {
            uint32_t gpio;
            if (!number(output,"gpio",63,&gpio))return SKAC_CORRUPT;
            s->board.gpio|=UINT64_C(1)<<gpio;
        }
        if(s->board.gpio) {
            s->board.configured=true;
            snprintf(s->board.name,sizeof(s->board.name),"Migrated assigned pins");
        }
    }
    const cJSON *peripherals = field(root, "peripherals");
    if (peripherals) {
        if (!cJSON_IsObject(peripherals))
            return SKAC_CORRUPT;
        cJSON *edit = cJSON_Duplicate(peripherals, true);
        if (!edit)
            return SKAC_CAPACITY;
        if (!cJSON_AddStringToObject(edit, "op", "peripherals")) {
            cJSON_Delete(edit);
            return SKAC_CAPACITY;
        }
        const char *error = NULL;
        const skac_result_t result = access_settings_edit(s, edit, &error);
        cJSON_Delete(edit);
        if (result != SKAC_OK)
            return SKAC_CORRUPT;
    }
    const cJSON *devices = field(root, "devices");
    if (!cJSON_IsArray(devices) || cJSON_GetArraySize(devices) > (int)SKAC_MAX_KEYPADS)
        return SKAC_CORRUPT;
    const cJSON *item;
    cJSON_ArrayForEach(item, devices)
    {
        access_device_t *d = &s->devices[s->device_count++];
        const cJSON *id = field(item, "id");
        if (!cJSON_IsString(id) || !access_device_id(id->valuestring, &d->id) ||
            !number(item, "generation", UINT32_MAX, &d->generation) ||
            !text(item, "lock_name", d->lock_name, sizeof(d->lock_name), false))
            return SKAC_CORRUPT;
    }
    const char *lists[] = {"outputs", "actions", "credentials"},
               *ops[] = {"output", "action", "credential"};
    for (size_t i = 0; i < 3; i++) {
        const cJSON *list = field(root, lists[i]);
        const int limit = i == 0   ? SKAC_MAX_OUTPUTS
                          : i == 1 ? SKAC_MAX_ACTIONS
                                   : SKAC_MAX_CREDENTIALS + SKAC_MAX_KEYPADS;
        if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) > limit)
            return SKAC_CORRUPT;
        cJSON_ArrayForEach(item, list)
        {
            cJSON *edit = cJSON_Duplicate(item, true);
            if (!edit)
                return SKAC_CAPACITY;
            cJSON_DeleteItemFromObjectCaseSensitive(edit, "op");
            if (!cJSON_AddStringToObject(edit, "op", ops[i])) {
                cJSON_Delete(edit);
                return SKAC_CAPACITY;
            }
            uint32_t saved_id = 0;
            if (i == 1) {
                if (!number(edit, "id", UINT32_MAX - 1, &saved_id) || !saved_id) {
                    cJSON_Delete(edit);
                    return SKAC_CORRUPT;
                }
                cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(edit, "id"), 0);
            }
            const char *error;
            const skac_result_t result = access_settings_edit(s, edit, &error);
            cJSON_Delete(edit);
            if (result != SKAC_OK)
                return SKAC_CORRUPT;
            if (i == 1)
                s->core.policy.actions[s->core.policy.action_count - 1].id = saved_id;
        }
    }
    // Credential exports include a display fallback for an unnamed Lock. Do
    // not turn that display text into a stored label during profile decoding.
    for (size_t i=0;i<s->device_count;i++)
        if (!text(cJSON_GetArrayItem(devices,(int)i),"lock_name",s->devices[i].lock_name,
                  sizeof(s->devices[i].lock_name),false)) return SKAC_CORRUPT;
    s->revision = revision;
    s->hardware.generation = generation;
    s->core.policy.hardware_generation = generation;
    return access_settings_validate(s);
}
