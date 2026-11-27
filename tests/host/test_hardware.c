// SPDX-License-Identifier: GPL-3.0-only
#include "skac_hardware.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define PIN(n) (UINT64_C(1) << (n))
static skac_config_t relay(skac_target_t target, int8_t pin)
{
    skac_config_t c;
    skac_config_defaults(target, &c);
    c.output_count = 1;
    c.outputs[0] = (skac_output_t){.gpio=pin, .mode=SKAC_OUTPUT_PULSE, .pulse_ms=200};
    strcpy(c.outputs[0].name,"Relay");
    return c;
}
int main(void)
{
    // Synthetic masks deliberately include every pin: mandatory reservations must
    // remain enforced even if caller-provided capability/declaration data is broad.
    skac_hardware_policy_t p = {.target=SKAC_TARGET_ESP32,
        .valid_gpio_mask=(PIN(40)-1), .output_gpio_mask=(PIN(34)-1),
        .module_declared_mask=(PIN(40)-1), .module_confirmed=true};
    skac_config_t c = relay(p.target, 18);
    skac_pin_error_t error;
    assert(skac_hardware_validate(&c, &p, &error) == SKAC_OK);
    assert(error.reason == SKAC_PIN_OK);
    p.module_confirmed = false;
    assert(skac_hardware_validate(&c, &p, &error) == SKAC_INVALID);
    assert(error.reason == SKAC_PIN_MODULE_UNCONFIRMED && error.gpio == 18);
    skac_config_defaults(p.target, &c);
    assert(skac_hardware_validate(&c, &p, &error) == SKAC_OK); // no LED/button required
    p.module_confirmed = true;
    const int8_t memory[] = {6,7,8,9,10,11,16,17};
    for (size_t i=0; i<sizeof(memory); ++i) {
        c=relay(p.target,memory[i]);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID);
        assert(error.reason==SKAC_PIN_MEMORY_RESERVED);
    }
    const int8_t straps[] = {0,2,5,12,15};
    for (size_t i=0; i<sizeof(straps); ++i) {
        c=relay(p.target,straps[i]);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID);
        assert(error.reason==SKAC_PIN_STRAPPING);
    }
    c=relay(p.target,13);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_DEBUG_RESERVED);
    c=relay(p.target,1);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_CONSOLE_RESERVED);
    c=relay(p.target,34);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_INPUT_ONLY);
    skac_config_defaults(p.target,&c); c.button_gpio=34;
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK); // input-only valid for button
    c.led_gpio=34;
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_CONFLICT);
    c.button_gpio=-1;
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_INPUT_ONLY);
    c=relay(p.target,18); p.extra_reserved_mask=PIN(18);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_PERIPHERAL_RESERVED);
    p.extra_reserved_mask=0; p.module_declared_mask &= ~PIN(18);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_MODULE_UNCONFIRMED);
    p.module_declared_mask |= PIN(18); p.valid_gpio_mask &= ~PIN(18); p.output_gpio_mask &= ~PIN(18);
    p.module_declared_mask &= ~PIN(18);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_ABSENT);
    p=(skac_hardware_policy_t){.target=SKAC_TARGET_ESP32C3,.valid_gpio_mask=PIN(22)-1,
       .output_gpio_mask=PIN(22)-1,.module_declared_mask=PIN(22)-1,.module_confirmed=true};
    const int8_t safe[] = {0,1,3,10};
    for (size_t i=0; i<sizeof(safe); ++i) {
        c=relay(p.target,safe[i]);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK);
    }
    for (int8_t pin=11; pin<=17; ++pin) {
        c=relay(p.target,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_MEMORY_RESERVED);
    }
    for (int8_t pin=18; pin<=19; ++pin) {
        c=relay(p.target,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_DEBUG_RESERVED);
    }
    const int8_t c3_straps[] = {2,8,9};
    for (size_t i=0; i<sizeof(c3_straps); ++i) {
        c=relay(p.target,c3_straps[i]);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_STRAPPING);
    }
    for (int8_t pin=4; pin<=7; ++pin) {
        c=relay(p.target,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_DEBUG_RESERVED);
    }
    for (int8_t pin=20; pin<=21; ++pin) {
        c=relay(p.target,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_CONSOLE_RESERVED);
    }
    c=relay(SKAC_TARGET_ESP32,18);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_UNSUPPORTED);
    c=relay(p.target,63);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_ABSENT);
    c.outputs[0].gpio=-2;
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_INVALID_CONFIG);
    p.output_gpio_mask=UINT64_MAX; c=relay(p.target,3);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_INVALID_POLICY);
    puts("PASS hardware: mandatory reservations, module declarations, target/capabilities, optional pins, conflicts");
    return 0;
}
