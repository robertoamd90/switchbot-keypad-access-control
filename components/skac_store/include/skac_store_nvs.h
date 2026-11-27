// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_STORE_NVS_H
#define SKAC_STORE_NVS_H
#include "skac_config.h"
skac_result_t skac_store_nvs_load(skac_target_t target, skac_config_t *out);
skac_result_t skac_store_nvs_save(const skac_config_t *candidate, uint64_t expected_generation);
#endif
