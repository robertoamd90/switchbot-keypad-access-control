#pragma once

typedef int gpio_num_t;
typedef enum { GPIO_MODE_DISABLE = 0, GPIO_MODE_INPUT, GPIO_MODE_OUTPUT } gpio_mode_t;
typedef enum { GPIO_PULLUP_ONLY = 1, GPIO_PULLDOWN_ONLY, GPIO_FLOATING } gpio_pull_mode_t;

#define ESP_OK 0
#define ESP_FAIL -1

int gpio_set_level(gpio_num_t gpio, unsigned level);
int gpio_set_direction(gpio_num_t gpio, gpio_mode_t mode);
int gpio_set_pull_mode(gpio_num_t gpio, gpio_pull_mode_t mode);
int gpio_reset_pin(gpio_num_t gpio);
int gpio_get_level(gpio_num_t gpio);
