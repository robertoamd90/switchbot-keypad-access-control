// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_OWNER_ADMIN_H
#define SKAC_OWNER_ADMIN_H
#include "skac_owner_store.h"
// Internal single-owner facade, never deserialize these types from a client.
// Initialize ONCE at startup under the documented crypto/RNG prerequisites.
// All storage operations run outside the local access task. Do not bypass this
// owner with parallel raw store writes or direct owner loads into auth.
typedef struct {
    skac_auth_t auth;
    skac_owner_io_t io;
    uint64_t persistent_generation;
    bool initialized;
} skac_owner_admin_t;
skac_result_t skac_owner_admin_init(skac_owner_admin_t *admin, const skac_owner_io_t *io,
    uint64_t boot_id, skac_auth_random_t random, void *random_context);
// Explicit trusted startup/recovery operation. Revokes first, never auto-claims,
// never erases. A missing/corrupt store leaves auth closed. Does not reset the
// current boot's login rate window or acknowledge a running KDF worker.
skac_result_t skac_owner_admin_reload(skac_owner_admin_t *admin);
// Transfer a record derived by the trusted bounded KDF worker (NOT a client
// verifier DTO); wipes record on EVERY path. Inputs may not alias admin/grant.
// Acquire a fresh CHANGE grant AFTER derivation, then call immediately. Rechecks
// authorization before any write. Revokes all sessions/deferred work before
// writing; ambiguous storage errors remain locked until explicit reload/reboot.
// Successful change requires a new login. No token/password/record is returned.
skac_result_t skac_owner_admin_replace(skac_owner_admin_t *admin,
    const skac_auth_grant_t *grant, skac_auth_record_t *record, uint64_t now_ms);
#endif
