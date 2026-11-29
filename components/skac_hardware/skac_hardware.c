// SPDX-License-Identifier: GPL-3.0-only
#include "skac_hardware.h"

#define PIN(n) (UINT64_C(1) << (n))
static skac_result_t fail(skac_pin_error_t *out, skac_pin_reason_t reason,
                          int pin, skac_result_t result)
{
    if (out) *out = (skac_pin_error_t){.reason = reason, .gpio = pin};
    return result;
}
static skac_result_t pin_check(int pin, bool output,
    const skac_hardware_policy_t *p, skac_pin_error_t *error)
{
    if (pin == SKAC_GPIO_UNUSED) return SKAC_OK;
    const uint64_t bit = PIN((unsigned)pin); // structural validation precedes shifts
    if (!(p->valid_gpio_mask & bit))
        return fail(error, SKAC_PIN_ABSENT, pin, SKAC_INVALID);
    if (p->platform_reserved_mask & bit)
        return fail(error, SKAC_PIN_PERIPHERAL_RESERVED, pin, SKAC_INVALID);
    if (p->extra_reserved_mask & bit)
        return fail(error, SKAC_PIN_PERIPHERAL_RESERVED, pin, SKAC_INVALID);
    if (output && !(p->output_gpio_mask & bit))
        return fail(error, SKAC_PIN_INPUT_ONLY, pin, SKAC_INVALID);
    if (!p->module_confirmed || !(p->module_declared_mask & bit))
        return fail(error, SKAC_PIN_MODULE_UNCONFIRMED, pin, SKAC_INVALID);
    return SKAC_OK;
}
skac_result_t skac_hardware_validate(const skac_config_t *c,
    const skac_hardware_policy_t *p, skac_pin_error_t *error)
{
    if (error) *error = (skac_pin_error_t){.reason=SKAC_PIN_OK, .gpio=-1};
    skac_result_t r = skac_config_validate(c);
    if (r != SKAC_OK) return fail(error, SKAC_PIN_INVALID_CONFIG, -1, r);
    if (!p || (p->target != SKAC_TARGET_ESP32 && p->target != SKAC_TARGET_ESP32C3) ||
        !p->valid_gpio_mask || (p->output_gpio_mask & ~p->valid_gpio_mask) ||
        (p->module_declared_mask & ~p->valid_gpio_mask))
        return fail(error, SKAC_PIN_INVALID_POLICY, -1, SKAC_INVALID);
    if (c->target != p->target)
        return fail(error, SKAC_PIN_WRONG_TARGET, -1, SKAC_UNSUPPORTED);
    r = pin_check(c->led_gpio, true, p, error);
    if (r != SKAC_OK) return r;
    r = pin_check(c->button_gpio, false, p, error);
    if (r != SKAC_OK) return r;
    for (size_t i = 0; i < c->output_count; ++i) {
        r = pin_check(c->outputs[i].gpio, true, p, error);
        if (r != SKAC_OK) return r;
    }
    return SKAC_OK;
}
