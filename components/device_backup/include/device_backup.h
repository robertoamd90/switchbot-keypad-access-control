// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "cJSON.h"
#include "esp_err.h"

// Exports a nonsecret device-settings envelope. This is not a complete clone:
// only the access section can be restored; other sections are reference-only.
cJSON *device_backup_export(void);
// Low-memory reference envelope; browser adds compact access data separately.
cJSON *device_backup_export_references(void);

// Restores only the access section through the normal access manager checks.
// Wi-Fi, AP, MQTT, administrator settings and keypad associations/keys are untouched.
esp_err_t device_backup_restore(const cJSON *backup, const char **error);
