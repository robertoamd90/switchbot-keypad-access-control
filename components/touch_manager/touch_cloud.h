// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>
// Inputs belong to the pairing worker. No account information is persisted.
esp_err_t touch_cloud_key(const char *email, const char *password, const uint8_t mac[6],
                         uint8_t key[16], uint8_t *slot, const char **error);

#define TOUCH_ACCOUNT_DEVICES_MAX 32u
typedef struct { char token[1537], region[9]; } touch_cloud_session_t;
typedef struct { uint8_t mac[6]; char name[64]; } touch_cloud_device_t;
esp_err_t touch_cloud_login(const char *email, const char *password, touch_cloud_session_t *session, const char **error);
esp_err_t touch_cloud_devices(const touch_cloud_session_t *session, touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX], size_t *count, const char **error);
esp_err_t touch_cloud_fetch_key(const touch_cloud_session_t *session, const uint8_t mac[6], uint8_t key[16], uint8_t *slot, const char **error);
