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
    c.outputs[0] = (skac_output_t){.gpio=pin};
    strcpy(c.outputs[0].name,"Relay");
    return c;
}
int main(void)
{
    // Pins are controlled by template declarations and actual platform ownership.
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
    const int8_t ordinary[] = {0,1,2,5,12,13,15,16,17};
    for(size_t i=0;i<sizeof(ordinary);i++){
        c=relay(p.target,ordinary[i]);assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK);
    }
    c=relay(p.target,6);p.platform_reserved_mask=PIN(6);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_PERIPHERAL_RESERVED);
    p.platform_reserved_mask=0;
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
    const int8_t declared[] = {0,1,2,3,4,5,6,7,8,9,10,20,21};
    for(size_t i=0;i<sizeof(declared);i++){
        c=relay(p.target,declared[i]);assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK);
    }
    // Flash/USB reservations are supplied by the selected SDK runtime, not a
    // second hardcoded board pin list. Even a broad template cannot override them.
    p.platform_reserved_mask=PIN(12)|PIN(18)|PIN(19);
    for(int8_t pin=0;pin<22;pin++)if(p.platform_reserved_mask&PIN(pin)){
        c=relay(p.target,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_PERIPHERAL_RESERVED);
    }
    c=relay(SKAC_TARGET_ESP32,18);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_UNSUPPORTED);
    c=relay(p.target,63);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_ABSENT);
    c.outputs[0].gpio=-2;
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_INVALID_CONFIG);
    p.output_gpio_mask=UINT64_MAX; c=relay(p.target,3);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID && error.reason==SKAC_PIN_INVALID_POLICY);
    // S3 uses the supplied native SoC mask. Exercise pins above bit 31 so a
    // 32-bit mask regression cannot make valid outputs disappear.
    const uint64_t s3_mask=(PIN(49)-1)&~(PIN(22)|PIN(23)|PIN(24)|PIN(25));
    p=(skac_hardware_policy_t){.target=SKAC_TARGET_ESP32S3,
       .valid_gpio_mask=s3_mask,.output_gpio_mask=s3_mask,
       .module_declared_mask=PIN(40),.module_confirmed=true};
    c=relay(SKAC_TARGET_ESP32S3,40);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK);
    p.platform_reserved_mask=PIN(40);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
           error.reason==SKAC_PIN_PERIPHERAL_RESERVED && error.gpio==40);
    p.platform_reserved_mask=0;
    // The pinned S3 candidate enables UART0 default pins and secondary USB
    // serial/JTAG. The native policy must reserve the UART pins as well.
    p.platform_reserved_mask=PIN(43)|PIN(44)|PIN(19)|PIN(20);
    for (int8_t pin=19;pin<=44;pin++) {
        if (!(p.platform_reserved_mask & PIN(pin))) continue;
        c=relay(SKAC_TARGET_ESP32S3,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
               error.reason==SKAC_PIN_PERIPHERAL_RESERVED);
    }
    p.platform_reserved_mask=0;
    c=relay(SKAC_TARGET_ESP32C3,40);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_UNSUPPORTED &&
           error.reason==SKAC_PIN_WRONG_TARGET);
    // C6's pinned SDK declares GPIO0..30 output-capable. The candidate uses
    // UART0 (16/17) and secondary USB Serial/JTAG (12/13); runtime template
    // declarations still decide which remaining pins a board exposes.
    const uint64_t c6_mask=(PIN(31)-1);
    p=(skac_hardware_policy_t){.target=SKAC_TARGET_ESP32C6,
       .valid_gpio_mask=c6_mask,.output_gpio_mask=c6_mask,
       .module_declared_mask=c6_mask,.module_confirmed=true,
       .platform_reserved_mask=PIN(12)|PIN(13)|PIN(16)|PIN(17)};
    c=relay(SKAC_TARGET_ESP32C6,30);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK);
    p.platform_reserved_mask|=PIN(30);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
           error.reason==SKAC_PIN_PERIPHERAL_RESERVED);
    for (int8_t pin=12;pin<=17;pin++) {
        if (!(p.platform_reserved_mask & PIN(pin))) continue;
        c=relay(SKAC_TARGET_ESP32C6,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
               error.reason==SKAC_PIN_PERIPHERAL_RESERVED);
    }
    c=relay(SKAC_TARGET_ESP32C6,31);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
           error.reason==SKAC_PIN_ABSENT);
    // C5's pinned SDK declares GPIO0..28 valid and output-capable. The
    // selected candidate reserves UART0 (11/12) and USB Serial/JTAG (13/14).
    const uint64_t c5_mask=PIN(29)-1;
    p=(skac_hardware_policy_t){.target=SKAC_TARGET_ESP32C5,
       .valid_gpio_mask=c5_mask,.output_gpio_mask=c5_mask,
       .module_declared_mask=c5_mask,.module_confirmed=true,
       .platform_reserved_mask=PIN(11)|PIN(12)|PIN(13)|PIN(14)};
    c=relay(SKAC_TARGET_ESP32C5,28);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_OK);
    for (int8_t pin=11;pin<=14;pin++) {
        c=relay(SKAC_TARGET_ESP32C5,pin);
        assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
               error.reason==SKAC_PIN_PERIPHERAL_RESERVED && error.gpio==pin);
    }
    c=relay(SKAC_TARGET_ESP32C5,29);
    assert(skac_hardware_validate(&c,&p,&error)==SKAC_INVALID &&
           error.reason==SKAC_PIN_ABSENT);
    puts("PASS hardware: actual platform ownership, template declarations, target/capabilities, optional pins, conflicts");
    return 0;
}
