// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_OWNER_NVS_H
#define SKAC_OWNER_NVS_H
#include "skac_owner_store.h"
// Sole startup owner, before any consumer. Requires already enabled flash
// encryption and preprovisioned encrypted NVS keys. Never creates keys/burns
// eFuses/erases or enables plaintext fallback. No hardware provisioning utility.
skac_result_t skac_owner_nvs_init(void);
skac_result_t skac_owner_nvs_load(skac_owner_snapshot_t *out);
skac_result_t skac_owner_nvs_save(const skac_auth_record_t *record, uint64_t expected);
#endif
