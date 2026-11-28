// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "access_settings.h"

#define ACCESS_PERSIST_MAX (24u * 1024u)

typedef bool (*access_persist_write_fn)(void *context, const uint8_t *data, size_t size);
typedef bool (*access_persist_read_fn)(void *context, uint8_t *data, size_t size);

bool access_persist_has_magic(const uint8_t *data, size_t size);
bool access_persist_encode_stream(const access_settings_t *settings, access_persist_write_fn write,
                                  void *context, size_t *written);
// Decode writes into caller-owned memory; on failure that destination is partial and must not be
// activated. Callers that need atomic replacement decode into a private candidate first.
bool access_persist_decode_stream(size_t size, skac_target_t target, access_persist_read_fn read,
                                  void *context, access_settings_t *settings);
bool access_persist_encode(const access_settings_t *settings, uint8_t *out, size_t capacity,
                          size_t *written);
bool access_persist_decode(const uint8_t *data, size_t size, skac_target_t target,
                          access_settings_t *settings);
