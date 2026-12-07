// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "cJSON.h"
#include "esp_err.h"

// Exports a nonsecret device-settings envelope. This is not a complete clone:
// access restores directly; Wi-Fi/AP/MQTT/auth use reviewed normal forms with
// password re-entry. Pairing metadata remains reference-only.
cJSON *device_backup_export(void);
// Low-memory reference envelope; browser adds compact access data separately.
cJSON *device_backup_export_references(void);

// Directly restores only the explicitly selected access section. Other sections
// use their existing manager routes after UI review; never a multi-store transaction.
// Wi-Fi, AP, MQTT, administrator settings and keypad associations/keys are untouched.
esp_err_t device_backup_restore(const cJSON *backup, const char **error);
