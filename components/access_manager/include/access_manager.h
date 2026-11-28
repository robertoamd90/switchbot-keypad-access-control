// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
#include "access_settings.h"
esp_err_t access_manager_start(skac_target_t);
// Called only by the native transport after successful supported verification.
// Copies to a fixed queue without waiting. No caller-controlled assurance flag.
void access_manager_event(const uint8_t mac[6], uint32_t generation, unsigned method,
                          uint32_t reference);
cJSON *access_manager_export(void);
esp_err_t access_manager_edit(const cJSON *, const char **error);
// Internal lifecycle operation, not an event injection or public policy command.
esp_err_t access_manager_forget_keypad(const uint8_t mac[6]);

// Explicit administrator-initiated update maintenance: safe inactive outputs.
esp_err_t access_manager_pause_outputs(bool paused);

// Nonsecret access-only configuration export; no Wi-Fi/admin/pair keys or tokens.
cJSON *access_manager_config_export(void);

// Local startup health only; does not require Wi-Fi, broker or internet.
bool access_manager_healthy(void);
