// SPDX-License-Identifier: GPL-3.0-only
#ifndef TOUCH_MANAGER_H
#define TOUCH_MANAGER_H
#include "esp_err.h"
#include "cJSON.h"
esp_err_t touch_manager_start(void);
esp_err_t touch_manager_scan(void);
// Explicit user-selected nearby address and confirmed physical Touch ownership.
// Copies bounded account inputs into one transient worker; never persists them.
esp_err_t touch_manager_pair(const char *address, const char *email, const char *password);
// Snapshots contain status/nearby addresses and normalized references only,
// never communication keys, nonces, plaintext frames or account information.
cJSON *touch_manager_export(void);
#endif
