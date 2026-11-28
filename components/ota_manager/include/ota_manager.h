// SPDX-License-Identifier: GPL-3.0-only
// Adapted from the pinned BBB manual upload interface.
#pragma once
#include <stddef.h>
#include "esp_err.h"
typedef struct ota_upload_session ota_upload_session_t;
esp_err_t ota_manager_upload_begin(size_t, ota_upload_session_t **);
esp_err_t ota_manager_upload_write(ota_upload_session_t *, const void *, size_t);
esp_err_t ota_manager_upload_finish(ota_upload_session_t *);
void ota_manager_upload_abort(ota_upload_session_t *);
