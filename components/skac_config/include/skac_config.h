// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_CONFIG_H
#define SKAC_CONFIG_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SKAC_CONFIG_SCHEMA 2u
#define SKAC_MAX_OUTPUTS 8u
#define SKAC_OUTPUT_NAME_SIZE 32u
#define SKAC_CONFIG_WIRE_MAX 352u
#define SKAC_GPIO_UNUSED (-1)
#define SKAC_PULSE_MAX_MS 60000u

typedef enum {
    SKAC_OK = 0, SKAC_INVALID, SKAC_UNSUPPORTED, SKAC_CORRUPT,
    SKAC_NOT_FOUND, SKAC_STORAGE_ERROR, SKAC_CONFLICT, SKAC_CAPACITY, SKAC_PROVIDER_ERROR, SKAC_DENIED
} skac_result_t;
typedef enum {
    SKAC_TARGET_ESP32 = 1,
    SKAC_TARGET_ESP32C3 = 2,
    SKAC_TARGET_ESP32S3 = 3,
    SKAC_TARGET_ESP32C6 = 4,
    SKAC_TARGET_ESP32C5 = 5
} skac_target_t;
bool skac_target_supported(skac_target_t target);
const char *skac_target_name(skac_target_t target);
bool skac_target_parse(const char *name, skac_target_t *target);
typedef struct {
    int8_t gpio;
    bool active_low;
    bool disabled; // Keep the entity configured, but do not initialize or actuate its GPIO.
    char name[SKAC_OUTPUT_NAME_SIZE];
} skac_output_t;
typedef struct {
    uint64_t generation;
    skac_target_t target;
    int8_t led_gpio;
    bool led_active_low;
    int8_t button_gpio;
    bool button_active_low;
    uint8_t output_count;
    skac_output_t outputs[SKAC_MAX_OUTPUTS];
} skac_config_t;

// Bounded printable UTF-8 labels; rejects controls, malformed encodings and empty text.
bool skac_label_valid(const char *text,size_t capacity);
// Structural validation only: target/module capability checks are separate.
void skac_config_defaults(skac_target_t target, skac_config_t *out);
skac_result_t skac_config_validate(const skac_config_t *config);
skac_result_t skac_config_encode(const skac_config_t *config, uint8_t *out,
                                  size_t capacity, size_t *written);
// Output remains unchanged on every failure. CRC detects damage, not an attacker.
skac_result_t skac_config_decode(const uint8_t *data, size_t length,
                                  skac_target_t target, skac_config_t *out);
uint32_t skac_crc32(const uint8_t *data, size_t length);
#endif
