// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
#include <stdint.h>
// Inputs belong to the pairing worker. No account information is persisted.
esp_err_t touch_cloud_key(const char *email, const char *password, const uint8_t mac[6],
                         uint8_t key[16], uint8_t *slot, const char **error);
