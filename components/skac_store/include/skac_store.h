// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_STORE_H
#define SKAC_STORE_H
#include "skac_config.h"
// Single-owner synchronous configuration I/O; never call from an access/BLE task.
// write() must atomically replace ONE key and durably commit before success.
// Failure may leave either old/new key: caller must reload before retry/apply.
typedef struct {
    void *context;
    skac_result_t (*read)(void *, const char *, uint8_t *, size_t, size_t *);
    skac_result_t (*write)(void *, const char *, const uint8_t *, size_t);
} skac_store_io_t;
skac_result_t skac_store_load(const skac_store_io_t *io, skac_target_t target,
                               skac_config_t *out);
// expected_generation=0 only for a previously unconfigured store. Config argument
// generation is ignored; committed copy gets expected+1. No schema migration yet.
skac_result_t skac_store_save(const skac_store_io_t *io, const skac_config_t *candidate,
                               uint64_t expected_generation);
#endif
