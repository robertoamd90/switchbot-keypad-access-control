// SPDX-License-Identifier: GPL-3.0-only
#include "skac_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void checksum(uint8_t *p, size_t n)
{
    uint32_t crc = skac_crc32(p, n - 4);
    for (unsigned i = 0; i < 4; ++i) p[n - 4 + i] = (uint8_t)(crc >> (8u * i));
}
static skac_config_t example(skac_target_t target)
{
    skac_config_t c;
    skac_config_defaults(target, &c);
    c.generation = UINT64_C(0x1020304050607080);
    c.output_count = 1;
    c.outputs[0] = (skac_output_t){.gpio=4, .active_low=true};
    strcpy(c.outputs[0].name, "Entrance");
    return c;
}
int main(void)
{
    assert(skac_crc32((const uint8_t *)"123456789", 9) == UINT32_C(0xcbf43926));
    skac_config_t c;
    skac_config_defaults(SKAC_TARGET_ESP32, &c);
    assert(c.led_gpio == -1 && c.button_gpio == -1 && !c.output_count);
    assert(skac_config_validate(&c) == SKAC_OK);
    assert(SKAC_TARGET_ESP32 == 1 && SKAC_TARGET_ESP32C3 == 2 &&
           SKAC_TARGET_ESP32S3 == 3 && SKAC_TARGET_ESP32C6 == 4 &&
           SKAC_TARGET_ESP32C5 == 5);
    assert(strcmp(skac_target_name(SKAC_TARGET_ESP32S3), "esp32s3") == 0);
    assert(strcmp(skac_target_name(SKAC_TARGET_ESP32C6), "esp32c6") == 0);
    assert(strcmp(skac_target_name(SKAC_TARGET_ESP32C5), "esp32c5") == 0);
    skac_target_t parsed = SKAC_TARGET_ESP32;
    assert(skac_target_parse("esp32s3", &parsed) && parsed == SKAC_TARGET_ESP32S3);
    assert(skac_target_parse("esp32c6", &parsed) && parsed == SKAC_TARGET_ESP32C6);
    assert(skac_target_parse("esp32c5", &parsed) && parsed == SKAC_TARGET_ESP32C5);
    assert(!skac_target_parse("esp32c4", &parsed));
    uint8_t wire[SKAC_CONFIG_WIRE_MAX], copy[SKAC_CONFIG_WIRE_MAX];
    size_t n = 99;
    assert(skac_config_encode(&c, wire, 31, &n) == SKAC_CAPACITY && n == 0);
    for (int t = SKAC_TARGET_ESP32; t <= SKAC_TARGET_ESP32C5; ++t) {
        c = example((skac_target_t)t);
        if (t == SKAC_TARGET_ESP32C3) c.outputs[0].disabled = true;
        assert(skac_config_encode(&c, wire, sizeof(wire), &n) == SKAC_OK && n == 72);
        assert(wire[8] == 0x80 && wire[15] == 0x10 && wire[20] == 255);
        assert(wire[31] == (c.outputs[0].disabled ? 1 : 0));
        skac_config_t decoded;
        assert(skac_config_decode(wire, n, c.target, &decoded) == SKAC_OK);
        assert(decoded.generation == c.generation && decoded.output_count == 1);
        assert(decoded.outputs[0].active_low);
        assert(decoded.outputs[0].disabled == c.outputs[0].disabled);
        assert(strcmp(decoded.outputs[0].name, "Entrance") == 0);
        size_t m = 0;
        assert(skac_config_encode(&decoded, copy, sizeof(copy), &m) == SKAC_OK);
        assert(m == n && memcmp(wire, copy, n) == 0);
        if (c.outputs[0].disabled) {
            // Schema-1 rows with the old reserved byte zero remain enabled.
            memcpy(copy, wire, n); copy[31] = 0; checksum(copy, n);
            assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_OK);
            assert(!decoded.outputs[0].disabled);
            // Only bit zero is assigned in the reserved byte.
            memcpy(copy, wire, n); copy[31] = 2; checksum(copy, n);
            assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        }
        const skac_target_t other = c.target == SKAC_TARGET_ESP32 ? SKAC_TARGET_ESP32C3 : SKAC_TARGET_ESP32;
        assert(skac_config_decode(wire, n, other, &decoded) == SKAC_UNSUPPORTED);
        for (size_t length = 0; length < n; ++length) {
            decoded = c;
            skac_config_t before = decoded;
            assert(skac_config_decode(wire, length, c.target, &decoded) != SKAC_OK);
            assert(memcmp(&decoded, &before, sizeof(decoded)) == 0);
        }
        for (size_t byte = 0; byte < n; ++byte) {
            memcpy(copy, wire, n);
            copy[byte] ^= 1;
            decoded = c;
            skac_config_t before = decoded;
            assert(skac_config_decode(copy, n, c.target, &decoded) != SKAC_OK);
            assert(memcmp(&decoded, &before, sizeof(decoded)) == 0);
        }
        // Schema 1 validates old operational values but migrates only physical
        // wiring. Pulse duration/mode belong to actions and are discarded.
        memcpy(copy, wire, n); copy[4] = 1; copy[30] = 1;
        copy[32] = 250; copy[33] = copy[34] = copy[35] = 0; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_OK);
        assert(decoded.outputs[0].gpio == 4 && decoded.outputs[0].disabled == c.outputs[0].disabled);
        memcpy(copy, wire, n); copy[4] = 1; copy[30] = 9; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        memcpy(copy, wire, n); copy[4] = 1; copy[30] = 1;
        copy[32] = 0x61; copy[33] = 0xea; copy[34] = copy[35] = 0; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        memcpy(copy, wire, n); copy[4] = 1; copy[30] = 2; copy[32] = 1; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        memcpy(copy, wire, n); copy[4] = 3; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_UNSUPPORTED);
        memcpy(copy, wire, n); copy[7] = 1; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        memcpy(copy, wire, n); copy[21] = 2; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        memcpy(copy, wire, n); memset(copy + 36, 'x', 32); checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
        memcpy(copy, wire, n); copy[67] = 'x'; checksum(copy, n);
        assert(skac_config_decode(copy, n, c.target, &decoded) == SKAC_CORRUPT);
    }
    c = example(SKAC_TARGET_ESP32);
    c.led_gpio = 4;
    assert(skac_config_validate(&c) == SKAC_CONFLICT);
    c.led_gpio = -2;
    assert(skac_config_validate(&c) == SKAC_INVALID);
    c.led_gpio = -1; c.button_gpio = 4;
    assert(skac_config_validate(&c) == SKAC_CONFLICT);
    c.button_gpio = -1; c.output_count = 9;
    assert(skac_config_validate(&c) == SKAC_INVALID);
    c.output_count = 1;
    assert(skac_config_validate(&c) == SKAC_OK);
    c = example(SKAC_TARGET_ESP32); c.outputs[0].name[0] = '\n';
    assert(skac_config_validate(&c) == SKAC_INVALID);
    c = example(SKAC_TARGET_ESP32); c.output_count = 2; c.outputs[1] = c.outputs[0];
    c.outputs[1].gpio = 5;
    assert(skac_config_validate(&c) == SKAC_CONFLICT); // duplicate logical name
    c = example(SKAC_TARGET_ESP32); c.output_count = SKAC_MAX_OUTPUTS;
    for (size_t i = 0; i < SKAC_MAX_OUTPUTS; ++i) {
        c.outputs[i] = (skac_output_t){.gpio=(int8_t)(4 + i)};
        (void)snprintf(c.outputs[i].name, sizeof(c.outputs[i].name), "Output%zu", i);
    }
    assert(skac_config_encode(&c, wire, sizeof(wire), &n) == SKAC_OK && n == sizeof(wire));
    assert(skac_config_decode(wire, n, c.target, &c) == SKAC_OK);
    puts("PASS config: roundtrip, truncation, corruption, canonical fields, target/schema, conflicts, bounds");
    return 0;
}
