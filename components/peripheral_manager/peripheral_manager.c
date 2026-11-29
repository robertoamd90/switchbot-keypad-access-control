// SPDX-License-Identifier: GPL-3.0-only
#include "peripheral_manager.h"
#include <string.h>
#include "driver/gpio.h"

#define BUTTON_DEBOUNCE_MS UINT64_C(50)
#define BUTTON_HOLD_MS UINT64_C(3000)
#define LED_BLINK_HALF_PERIOD_MS UINT64_C(500)

static uint32_t inactive_level(bool active_low)
{
    return active_low ? 1u : 0u;
}

void peripheral_manager_init(peripheral_manager_t *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->led_gpio = SKAC_GPIO_UNUSED;
    state->button_gpio = SKAC_GPIO_UNUSED;
}

skac_result_t peripheral_manager_release(peripheral_manager_t *state)
{
    if (!state)
        return SKAC_INVALID;
    bool failed = false;
    if (state->led_assigned) {
        state->led_ready = false;
        if (gpio_set_level((gpio_num_t)state->led_gpio,
                           inactive_level(state->led_active_low)) != ESP_OK) {
            state->led_level_known = false;
            failed = true;
        } else {
            state->led_level_known = true;
            state->led_on = false;
            if (gpio_reset_pin((gpio_num_t)state->led_gpio) == ESP_OK) {
                state->led_assigned = false;
                state->led_gpio = SKAC_GPIO_UNUSED;
                state->led_level_known = false;
            } else {
                failed = true;
            }
        }
    }
    if (state->button_assigned) {
        state->button_ready = false;
        if (gpio_reset_pin((gpio_num_t)state->button_gpio) == ESP_OK) {
            state->button_assigned = false;
            state->button_gpio = SKAC_GPIO_UNUSED;
            state->button_ready = false;
            state->button_armed = false;
            state->button_raw_known = false;
            state->button_press_timing = false;
            state->button_request_sent = false;
        } else {
            failed = true;
        }
    }
    state->tick_clock_valid = false;
    return failed ? SKAC_PROVIDER_ERROR : SKAC_OK;
}

skac_result_t peripheral_manager_apply(peripheral_manager_t *state,
                                      const skac_config_t *config, uint64_t now_ms)
{
    if (!state || !config || skac_config_validate(config) != SKAC_OK)
        return SKAC_INVALID;
    if (peripheral_manager_release(state) != SKAC_OK)
        return SKAC_PROVIDER_ERROR;

    state->led_gpio = config->led_gpio;
    state->led_active_low = config->led_active_low;
    state->led_assigned = config->led_gpio >= 0;
    state->led_ready = false;
    state->button_gpio = config->button_gpio;
    state->button_active_low = config->button_active_low;
    state->button_assigned = config->button_gpio >= 0;
    state->button_ready = false;
    state->button_armed = false;
    state->button_raw_known = false;
    state->button_stable_pressed = false;
    state->button_press_timing = false;
    state->button_request_sent = false;
    state->tick_clock_valid = true;
    state->last_tick_ms = now_ms;
    state->led_level_known = false;

    if (state->led_assigned) {
        if (gpio_set_level((gpio_num_t)state->led_gpio,
                           inactive_level(state->led_active_low)) != ESP_OK)
            return SKAC_PROVIDER_ERROR;
        state->led_level_known = true;
        state->led_on = false;
        if (gpio_set_direction((gpio_num_t)state->led_gpio, GPIO_MODE_OUTPUT) != ESP_OK)
            return SKAC_PROVIDER_ERROR;
        state->led_ready = true;
    }
    if (state->button_assigned) {
        if (gpio_set_direction((gpio_num_t)state->button_gpio, GPIO_MODE_INPUT) != ESP_OK)
            return SKAC_PROVIDER_ERROR;
        // Original ESP32 GPIO 34–39 are input-only and have no internal pulls.
        if (!(config->target == SKAC_TARGET_ESP32 && config->button_gpio >= 34)) {
            const gpio_pull_mode_t pull = config->button_active_low
                ? GPIO_PULLUP_ONLY : GPIO_PULLDOWN_ONLY;
            if (gpio_set_pull_mode((gpio_num_t)state->button_gpio, pull) != ESP_OK)
                return SKAC_PROVIDER_ERROR;
        }
        state->button_ready = true;
    }
    return SKAC_OK;
}

static skac_result_t tick_button(peripheral_manager_t *state, uint64_t now_ms,
                                 bool *recovery_requested)
{
    if (!state->button_assigned || !state->button_ready)
        return SKAC_OK;
    const int level = gpio_get_level((gpio_num_t)state->button_gpio);
    if (level < 0)
        return SKAC_PROVIDER_ERROR;
    const bool pressed = state->button_active_low ? level == 0 : level != 0;
    if (!state->button_raw_known) {
        state->button_raw_known = true;
        state->button_raw_pressed = pressed;
        state->button_raw_since_ms = now_ms;
    } else if (pressed != state->button_raw_pressed) {
        state->button_raw_pressed = pressed;
        state->button_raw_since_ms = now_ms;
    }

    if (now_ms >= state->button_raw_since_ms &&
        now_ms - state->button_raw_since_ms >= BUTTON_DEBOUNCE_MS) {
        if (state->button_stable_pressed != state->button_raw_pressed) {
            state->button_stable_pressed = state->button_raw_pressed;
            if (state->button_stable_pressed) {
                state->button_press_timing = state->button_armed;
                state->button_pressed_since_ms = now_ms;
            } else {
                state->button_press_timing = false;
                state->button_request_sent = false;
                state->button_armed = true;
            }
        } else if (!state->button_armed && !state->button_raw_pressed) {
            // Startup/config/clock recovery only arms after a stable release.
            state->button_armed = true;
        }
    }
    if (state->button_armed && state->button_stable_pressed &&
        state->button_press_timing && !state->button_request_sent &&
        now_ms >= state->button_pressed_since_ms &&
        now_ms - state->button_pressed_since_ms >= BUTTON_HOLD_MS) {
        *recovery_requested = true;
        state->button_request_sent = true;
    }
    return SKAC_OK;
}

skac_result_t peripheral_manager_tick(peripheral_manager_t *state, uint64_t now_ms,
                                     bool healthy, bool *recovery_requested)
{
    if (!state || !recovery_requested)
        return SKAC_INVALID;
    *recovery_requested = false;
    if (state->tick_clock_valid && now_ms < state->last_tick_ms) {
        state->button_armed = false;
        state->button_raw_known = false;
        state->button_stable_pressed = false;
        state->button_press_timing = false;
        state->button_request_sent = false;
    }
    state->tick_clock_valid = true;
    state->last_tick_ms = now_ms;

    if (state->led_assigned && state->led_ready) {
        const bool led_on = healthy ||
            ((now_ms / LED_BLINK_HALF_PERIOD_MS) % UINT64_C(2) == 0);
        if (!state->led_level_known || led_on != state->led_on) {
            const bool physical_high = led_on != state->led_active_low;
            if (gpio_set_level((gpio_num_t)state->led_gpio,
                               physical_high ? 1u : 0u) != ESP_OK) {
                state->led_level_known = false;
                return SKAC_PROVIDER_ERROR;
            }
            state->led_on = led_on;
            state->led_level_known = true;
        }
    }
    return tick_button(state, now_ms, recovery_requested);
}
