// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "skac_config.h"
#define TOUCH_KEYPADS_MAX 4u
#define TOUCH_NAME_SIZE 64u
#define TOUCH_DEVICES_WIRE_MAX (12u + TOUCH_KEYPADS_MAX * 92u)
typedef struct {
    uint8_t address_type, mac[6], key[16];
    uint32_t generation;
    char name[TOUCH_NAME_SIZE];
    int battery; // -1 unknown; persisted snapshot, never a live-value claim
} touch_device_record_t;
typedef struct { size_t count; touch_device_record_t records[TOUCH_KEYPADS_MAX]; } touch_devices_t;
// Private settings codec, never a public export. Caller wipes encoded key bytes.
skac_result_t touch_devices_encode(const touch_devices_t *devices, uint8_t *out,
                                   size_t capacity, size_t *written);
// Failure clears output; corrupt new-format state must not fall back to legacy.
skac_result_t touch_devices_decode(const uint8_t *data, size_t length, touch_devices_t *out);
skac_result_t touch_devices_legacy(const uint8_t *data, size_t length, const char *name,
                                   touch_devices_t *out);
