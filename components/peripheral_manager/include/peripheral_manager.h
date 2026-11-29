// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "skac_config.h"

typedef struct {
    int led_gpio;
    int button_gpio;
    bool led_active_low;
    bool button_active_low;
    bool led_assigned;
    bool led_ready;
    bool button_assigned;
    bool led_level_known;
    bool led_on;
    bool button_ready;
    bool tick_clock_valid;
    uint64_t last_tick_ms;
    bool button_raw_known;
    bool button_raw_pressed;
    uint64_t button_raw_since_ms;
    bool button_stable_pressed;
    bool button_armed;
    bool button_press_timing;
    uint64_t button_pressed_since_ms;
    bool button_request_sent;
} peripheral_manager_t;

// Initializes only caller-owned memory; it performs no GPIO operations.
void peripheral_manager_init(peripheral_manager_t *state);

// Drives the assigned LED inactive before resetting it, then releases the input.
// Failed pins remain recorded so a later call can retry their release.
skac_result_t peripheral_manager_release(peripheral_manager_t *state);

// The caller must validate board/module policy before applying the configuration.
// Configured LED/button pins are initialized inactive/input respectively.
skac_result_t peripheral_manager_apply(peripheral_manager_t *state,
                                      const skac_config_t *config, uint64_t now_ms);

// Healthy status is solid LED; unhealthy status blinks at 500 ms intervals.
// A debounced 3 s button hold requests recovery once until the button is released.
skac_result_t peripheral_manager_tick(peripheral_manager_t *state, uint64_t now_ms,
                                     bool healthy, bool *recovery_requested);
