// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_OWNER_STORE_H
#define SKAC_OWNER_STORE_H
#include "skac_auth.h"
#define SKAC_OWNER_WIRE_SIZE 92u
// INTERNAL protected-store boundary, never a REST/backup object. Single storage
// owner, outside local-access tasks. Every operation rechecks protection.
// read/write operate on ONE authoritative blob; write atomically replaces it and
// durably commits before success. An error may leave old OR new state; lock auth
// and reload before applying/retrying. No history fallback, erase or key creation.
typedef struct {
    void *context;
    skac_result_t (*protection)(void *);
    skac_result_t (*read)(void *, uint8_t *, size_t, size_t *);
    skac_result_t (*write)(void *, const uint8_t *, size_t);
} skac_owner_io_t;
typedef struct {
    uint64_t generation;
    skac_auth_record_t record; // sensitive: caller must wipe after use
} skac_owner_snapshot_t;
// All failures preserve out. NOT_FOUND is NOT permission to claim ownership.
skac_result_t skac_owner_load(const skac_owner_io_t *io, skac_owner_snapshot_t *out);
// expected=0 only for absence confirmed inside the authorized ownership facade;
// otherwise CAS update. No public claiming/reset route is supplied by this API.
// Record is sensitive, input generation ignored; successful save uses expected+1.
skac_result_t skac_owner_save(const skac_owner_io_t *io,
    const skac_auth_record_t *record, uint64_t expected);
#endif
