// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_HARDWARE_H
#define SKAC_HARDWARE_H
#include "skac_config.h"

typedef struct {
    skac_target_t target;
    uint64_t valid_gpio_mask;
    uint64_t output_gpio_mask;
    uint64_t module_declared_mask;
    uint64_t extra_reserved_mask;
    uint64_t platform_reserved_mask; // Actual SDK driver/memory ownership, not a board blacklist.
    bool module_confirmed;
} skac_hardware_policy_t;
typedef enum {
    SKAC_PIN_OK = 0, SKAC_PIN_INVALID_CONFIG, SKAC_PIN_INVALID_POLICY,
    SKAC_PIN_WRONG_TARGET, SKAC_PIN_ABSENT, SKAC_PIN_INPUT_ONLY,
    SKAC_PIN_MEMORY_RESERVED, SKAC_PIN_STRAPPING, SKAC_PIN_DEBUG_RESERVED,
    SKAC_PIN_CONSOLE_RESERVED, SKAC_PIN_PERIPHERAL_RESERVED,
    SKAC_PIN_MODULE_UNCONFIRMED
} skac_pin_reason_t;
typedef struct {
    skac_pin_reason_t reason;
    int gpio;
} skac_pin_error_t;

// Pure policy check. This API never writes GPIO or applies a configuration.
skac_result_t skac_hardware_validate(const skac_config_t *config,
    const skac_hardware_policy_t *policy, skac_pin_error_t *error);
// Native adapter obtains valid/output masks from the selected SDK SoC headers.
// Module declarations can further restrict but never override reserved pins.
skac_hardware_policy_t skac_hardware_native_policy(uint64_t module_declared_mask,
    uint64_t extra_reserved_mask, bool module_confirmed);
#endif
