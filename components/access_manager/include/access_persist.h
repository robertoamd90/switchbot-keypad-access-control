// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "access_settings.h"

#define ACCESS_PERSIST_MAX (24u * 1024u)
// Shared by all HTTP request content and MQTT payloads stored outside the action record.
#define ACCESS_HTTP_PROFILE_CONTENT_MAX 8192u

typedef struct {
    size_t http_content_bytes;
    size_t reserved_bytes;
} access_persist_budget_t;

// Admission for configuration edits. Keep this separate from the codec so
// existing profiles, private snapshots and rollback images remain readable.
access_persist_budget_t access_persist_budget(const access_settings_t *settings);
bool access_persist_admit(const access_settings_t *settings, access_persist_budget_t previous,
                          const char **error);

typedef bool (*access_persist_write_fn)(void *context, const uint8_t *data, size_t size);
typedef bool (*access_persist_read_fn)(void *context, uint8_t *data, size_t size);

bool access_persist_has_magic(const uint8_t *data, size_t size);
bool access_persist_encode_stream(const access_settings_t *settings, access_persist_write_fn write,
                                  void *context, size_t *written);
// Borrowed writes carry immutable request and long MQTT payload spans without
// copying them into a transaction buffer. The callback receives only those bytes.
bool access_persist_encode_borrowed(const access_settings_t *settings,
                                    access_persist_write_fn write,
                                    access_persist_write_fn borrow, void *context,
                                    size_t *written);
// Portable backup codec with HTTP request fields redacted and HTTP actions disabled.
bool access_persist_export_stream(const access_settings_t *settings, access_persist_write_fn write,
                                  void *context, size_t *written);
// Decode into fresh caller-owned storage. Releases any partially decoded
// requests on failure. Decode untrusted replacement data into a private candidate.
bool access_persist_decode_stream(size_t size, skac_target_t target, access_persist_read_fn read,
                                  void *context, access_settings_t *settings);
// Internal snapshot decode. Every external request or payload must have a matching pin.
bool access_persist_decode_pinned(size_t size, skac_target_t target, access_persist_read_fn read,
                                  void *context, access_settings_t *settings,
                                  access_http_data_t *const pins[SKAC_MAX_ACTIONS]);
bool access_persist_encode(const access_settings_t *settings, uint8_t *out, size_t capacity,
                          size_t *written);
bool access_persist_decode(const uint8_t *data, size_t size, skac_target_t target,
                          access_settings_t *settings);
