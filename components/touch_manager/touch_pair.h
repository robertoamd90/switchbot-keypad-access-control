// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "host/ble_hs.h"
#include "esp_err.h"
// Provisioning only. Manufacturer CTR exchange is not runtime authentication.
esp_err_t touch_pair_run(uint8_t own_address_type, const ble_addr_t *target,
    const uint8_t communication_key[16], uint8_t slot, const uint8_t shared_key[16],
    const uint8_t lock_mac[6], const char **error, void (*progress)(unsigned,const char *));
