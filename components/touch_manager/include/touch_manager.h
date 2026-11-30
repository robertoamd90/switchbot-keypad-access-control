// SPDX-License-Identifier: GPL-3.0-only
#ifndef TOUCH_MANAGER_H
#define TOUCH_MANAGER_H
#include "esp_err.h"
#include "cJSON.h"
esp_err_t touch_manager_start(void);
esp_err_t touch_manager_scan(void);
// Guided account login, logout and selection of an account-matched nearby Touch.
// Password is transient; manufacturer token stays only in bounded-lifetime RAM.
esp_err_t touch_manager_login(const char *email, const char *password);
esp_err_t touch_manager_logout(void);
esp_err_t touch_manager_pair(const char *address);
// Remove this controller's association only; does not erase physical credentials.
esp_err_t touch_manager_remove(const char *address, uint32_t generation);
// Snapshots expose device names/MAC, status and normalized references,
// never communication keys, nonces, frames, account passwords or tokens.
esp_err_t touch_manager_nfc_scan(const char *address, uint32_t generation);
bool touch_manager_nfc_scan_busy(void);
cJSON *touch_manager_export(void);
bool touch_manager_healthy(void);
bool touch_manager_setup_busy(void);
#endif
