// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
typedef struct {const char *server;} esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(name) ((esp_sntp_config_t){name})
#define pdMS_TO_TICKS(ms) (ms)
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *configuration);
esp_err_t esp_netif_sntp_sync_wait(unsigned timeout);
