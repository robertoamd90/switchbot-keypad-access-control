// SPDX-License-Identifier: GPL-3.0-only
#include "peripheral_manager.h"
#include "driver/gpio.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef struct { char op; int pin; int value; } gpio_call_t;
static gpio_call_t calls[256];
static size_t call_count;
static int input_levels[64];
static int fail_level_gpio = -1, fail_direction_gpio = -1, fail_pull_gpio = -1;
static int fail_reset_gpio = -1, fail_read_gpio = -1;

static void record(char op, int pin, int value)
{
    assert(call_count < sizeof(calls) / sizeof(calls[0]));
    calls[call_count++] = (gpio_call_t){op, pin, value};
}

int gpio_set_level(gpio_num_t gpio, unsigned level)
{
    record('L', gpio, (int)level);
    return gpio == fail_level_gpio ? ESP_FAIL : ESP_OK;
}

int gpio_set_direction(gpio_num_t gpio, gpio_mode_t mode)
{
    record('D', gpio, (int)mode);
    return gpio == fail_direction_gpio ? ESP_FAIL : ESP_OK;
}

int gpio_set_pull_mode(gpio_num_t gpio, gpio_pull_mode_t mode)
{
    record('P', gpio, (int)mode);
    return gpio == fail_pull_gpio ? ESP_FAIL : ESP_OK;
}

int gpio_reset_pin(gpio_num_t gpio)
{
    record('R', gpio, 0);
    return gpio == fail_reset_gpio ? ESP_FAIL : ESP_OK;
}

int gpio_get_level(gpio_num_t gpio)
{
    record('G', gpio, 0);
    return gpio == fail_read_gpio ? -1 : input_levels[gpio];
}

static size_t find_call(char op, int pin, size_t from)
{
    for (size_t i = from; i < call_count; i++)
        if (calls[i].op == op && calls[i].pin == pin)
            return i;
    return SIZE_MAX;
}

static void clear_calls(void) { call_count = 0; }

static void clear_failures(void)
{
    fail_level_gpio = fail_direction_gpio = fail_pull_gpio = -1;
    fail_reset_gpio = fail_read_gpio = -1;
}

static skac_config_t config(skac_target_t target, int led, bool led_low,
                            int button, bool button_low)
{
    skac_config_t cfg;
    skac_config_defaults(target, &cfg);
    cfg.generation = 1;
    cfg.led_gpio = (int8_t)led;
    cfg.led_active_low = led_low;
    cfg.button_gpio = (int8_t)button;
    cfg.button_active_low = button_low;
    assert(skac_config_validate(&cfg) == SKAC_OK);
    return cfg;
}

static void test_init_and_optional_pins(void)
{
    peripheral_manager_t state;
    clear_calls();
    peripheral_manager_init(&state);
    assert(call_count == 0 && state.led_gpio == SKAC_GPIO_UNUSED &&
           state.button_gpio == SKAC_GPIO_UNUSED);
    skac_config_t empty = config(SKAC_TARGET_ESP32C3, -1, false, -1, false);
    assert(peripheral_manager_apply(&state, &empty, 0) == SKAC_OK);
    assert(call_count == 0);
    assert(peripheral_manager_release(&state) == SKAC_OK && call_count == 0);
}

static void test_initialization_order_polarity_and_led(void)
{
    peripheral_manager_t state;
    peripheral_manager_init(&state);
    clear_calls();
    skac_config_t cfg = config(SKAC_TARGET_ESP32C3, 4, true, 5, true);
    assert(peripheral_manager_apply(&state, &cfg, 0) == SKAC_OK);
    const size_t led_level = find_call('L', 4, 0);
    const size_t led_direction = find_call('D', 4, 0);
    const size_t button_direction = find_call('D', 5, 0);
    const size_t button_pull = find_call('P', 5, 0);
    assert(led_level < led_direction && led_direction < button_direction &&
           button_direction < button_pull);
    assert(calls[led_level].value == 1); // Active-low LED is latched off first.
    assert(calls[button_direction].value == GPIO_MODE_INPUT &&
           calls[button_pull].value == GPIO_PULLUP_ONLY);

    clear_calls();
    bool recover = false;
    assert(peripheral_manager_tick(&state, 0, true, &recover) == SKAC_OK && !recover);
    assert(calls[0].op == 'L' && calls[0].pin == 4 && calls[0].value == 0);
    clear_calls();
    assert(peripheral_manager_tick(&state, 1, true, &recover) == SKAC_OK && call_count == 1);
    clear_calls();
    assert(peripheral_manager_tick(&state, 500, false, &recover) == SKAC_OK);
    assert(calls[0].op == 'L' && calls[0].value == 1);
    clear_calls();
    assert(peripheral_manager_tick(&state, 1000, false, &recover) == SKAC_OK);
    assert(calls[0].op == 'L' && calls[0].value == 0);
}

static void test_input_only_button_skips_pull(void)
{
    peripheral_manager_t state;
    peripheral_manager_init(&state);
    clear_calls();
    skac_config_t cfg = config(SKAC_TARGET_ESP32, -1, false, 36, true);
    assert(peripheral_manager_apply(&state, &cfg, 10) == SKAC_OK);
    assert(find_call('D', 36, 0) != SIZE_MAX && find_call('P', 36, 0) == SIZE_MAX);
}

static void test_button_debounce_hold_release_and_retrigger(void)
{
    peripheral_manager_t state;
    peripheral_manager_init(&state);
    skac_config_t cfg = config(SKAC_TARGET_ESP32C3, -1, false, 5, true);
    input_levels[5] = 1;
    assert(peripheral_manager_apply(&state, &cfg, 0) == SKAC_OK);
    bool recover = false;
    assert(peripheral_manager_tick(&state, 0, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 49, true, &recover) == SKAC_OK && !state.button_armed);
    assert(peripheral_manager_tick(&state, 50, true, &recover) == SKAC_OK && state.button_armed);

    input_levels[5] = 0;
    assert(peripheral_manager_tick(&state, 60, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 109, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 110, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 3109, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 3110, true, &recover) == SKAC_OK && recover);
    assert(peripheral_manager_tick(&state, 5000, true, &recover) == SKAC_OK && !recover);

    input_levels[5] = 1;
    assert(peripheral_manager_tick(&state, 5010, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 5060, true, &recover) == SKAC_OK && state.button_armed);
    input_levels[5] = 0;
    assert(peripheral_manager_tick(&state, 5070, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 5120, true, &recover) == SKAC_OK && !recover);
    assert(peripheral_manager_tick(&state, 8120, true, &recover) == SKAC_OK && recover);
}

static void test_stuck_button_and_clock_regression_require_release(void)
{
    peripheral_manager_t state;
    peripheral_manager_init(&state);
    skac_config_t cfg = config(SKAC_TARGET_ESP32C3, -1, false, 5, true);
    input_levels[5] = 0;
    assert(peripheral_manager_apply(&state, &cfg, 1000) == SKAC_OK);
    bool recover = false;
    for (uint64_t now = 1000; now <= 10000; now += 500)
        assert(peripheral_manager_tick(&state, now, false, &recover) == SKAC_OK && !recover);
    input_levels[5] = 1;
    assert(peripheral_manager_tick(&state, 10010, false, &recover) == SKAC_OK);
    assert(peripheral_manager_tick(&state, 10060, false, &recover) == SKAC_OK && state.button_armed);
    input_levels[5] = 0;
    assert(peripheral_manager_tick(&state, 10070, false, &recover) == SKAC_OK);
    assert(peripheral_manager_tick(&state, 10120, false, &recover) == SKAC_OK);
    assert(peripheral_manager_tick(&state, 13120, false, &recover) == SKAC_OK && recover);

    input_levels[5] = 1;
    assert(peripheral_manager_tick(&state, 1, false, &recover) == SKAC_OK && !recover &&
           !state.button_armed);
    input_levels[5] = 0;
    for (uint64_t now = 100; now <= 5000; now += 500)
        assert(peripheral_manager_tick(&state, now, false, &recover) == SKAC_OK && !recover);
    input_levels[5] = 1;
    assert(peripheral_manager_tick(&state, 5010, false, &recover) == SKAC_OK);
    assert(peripheral_manager_tick(&state, 5060, false, &recover) == SKAC_OK && state.button_armed);
}

static void test_release_reassign_and_partial_errors(void)
{
    peripheral_manager_t state;
    peripheral_manager_init(&state);
    skac_config_t first = config(SKAC_TARGET_ESP32C3, 4, false, 5, false);
    assert(peripheral_manager_apply(&state, &first, 0) == SKAC_OK);
    clear_calls();
    assert(peripheral_manager_release(&state) == SKAC_OK);
    const size_t led_off = find_call('L', 4, 0);
    const size_t led_reset = find_call('R', 4, 0);
    const size_t button_reset = find_call('R', 5, 0);
    assert(led_off < led_reset && led_reset < button_reset && calls[led_off].value == 0);
    assert(!state.led_assigned && !state.button_assigned);
    skac_config_t next = config(SKAC_TARGET_ESP32C3, 6, true, -1, false);
    assert(peripheral_manager_apply(&state, &next, 20) == SKAC_OK && state.led_gpio == 6);

    clear_calls();
    fail_reset_gpio = 6;
    assert(peripheral_manager_release(&state) == SKAC_PROVIDER_ERROR && state.led_assigned);
    assert(calls[0].op == 'L' && calls[0].value == 1 && find_call('R', 6, 0) != SIZE_MAX);
    clear_calls();
    bool recover = false;
    assert(peripheral_manager_tick(&state, 21, true, &recover) == SKAC_OK && call_count == 0);
    clear_failures();
    assert(peripheral_manager_release(&state) == SKAC_OK && !state.led_assigned);

    clear_calls();
    next = config(SKAC_TARGET_ESP32C3, 4, false, 5, true);
    fail_direction_gpio = 4;
    assert(peripheral_manager_apply(&state, &next, 30) == SKAC_PROVIDER_ERROR);
    assert(state.led_assigned && state.led_level_known && state.button_assigned);
    assert(find_call('L', 4, 0) < find_call('D', 4, 0));
    clear_failures();
    assert(peripheral_manager_release(&state) == SKAC_OK && !state.led_assigned &&
           !state.button_assigned);

    clear_calls();
    next = config(SKAC_TARGET_ESP32C3, -1, false, 5, true);
    fail_pull_gpio = 5;
    assert(peripheral_manager_apply(&state, &next, 40) == SKAC_PROVIDER_ERROR &&
           state.button_assigned && !state.button_ready);
    clear_failures();
    assert(peripheral_manager_release(&state) == SKAC_OK && !state.button_assigned);

    next = config(SKAC_TARGET_ESP32C3, -1, false, 5, true);
    assert(peripheral_manager_apply(&state, &next, 50) == SKAC_OK);
    fail_reset_gpio = 5;
    assert(peripheral_manager_release(&state) == SKAC_PROVIDER_ERROR && state.button_assigned &&
           !state.button_ready);
    clear_failures();
    assert(peripheral_manager_release(&state) == SKAC_OK && !state.button_assigned);
}

static void test_gpio_read_error(void)
{
    peripheral_manager_t state;
    peripheral_manager_init(&state);
    skac_config_t cfg = config(SKAC_TARGET_ESP32C3, -1, false, 5, true);
    assert(peripheral_manager_apply(&state, &cfg, 0) == SKAC_OK);
    fail_read_gpio = 5;
    bool recover = false;
    assert(peripheral_manager_tick(&state, 0, true, &recover) == SKAC_PROVIDER_ERROR && !recover);
}

int main(void)
{
    test_init_and_optional_pins();
    test_initialization_order_polarity_and_led();
    test_input_only_button_skips_pull();
    test_button_debounce_hold_release_and_retrigger();
    test_stuck_button_and_clock_regression_require_release();
    test_release_reassign_and_partial_errors();
    test_gpio_read_error();
    puts("PASS peripheral LED/button service on synthetic GPIO only");
    return 0;
}
