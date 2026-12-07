// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "access_settings.h"

typedef bool (*access_json_callback_t)(const char *data, size_t size, void *context);

// Writes the same schema-4 configuration as access_settings_export(), without
// allocating a settings copy or JSON tree. The caller owns a stable settings
// view for the entire call. Each callback receives at most 64 bytes; false stops
// immediately and leaves any already-written prefix with the caller. config_only
// redacts HTTP request data and marks it as unconfigured for restorable exports.
// Writes one escaped JSON string from a NUL-terminated field of at most capacity bytes.
bool access_json_string(access_json_callback_t, void *context, const char *text, size_t capacity);
bool access_json_write(const access_settings_t *, access_json_callback_t, void *context,
                      bool config_only);
