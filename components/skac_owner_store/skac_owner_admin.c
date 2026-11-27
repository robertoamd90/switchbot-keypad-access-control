// SPDX-License-Identifier: GPL-3.0-only
#include "skac_owner_admin.h"

skac_result_t skac_owner_admin_init(skac_owner_admin_t *a, const skac_owner_io_t *io,
    uint64_t boot, skac_auth_random_t random, void *context)
{
    if (!a) return SKAC_INVALID;
    skac_crypto_zero(a, sizeof(*a));
    if (!io || !io->protection || !io->read || !io->write ||
        skac_auth_init(&a->auth, boot, random, context) != SKAC_AUTH_OK) return SKAC_INVALID;
    a->io = *io;
    a->initialized = true;
    return SKAC_OK;
}
skac_result_t skac_owner_admin_reload(skac_owner_admin_t *a)
{
    if (!a || !a->initialized) return SKAC_INVALID;
    skac_auth_lock(&a->auth);
    a->persistent_generation = 0;
    skac_owner_snapshot_t snapshot = {0};
    skac_result_t status = skac_owner_load(&a->io, &snapshot);
    if (status == SKAC_OK) {
        if (skac_auth_load_record(&a->auth, &snapshot.record) != SKAC_AUTH_OK)
            status = SKAC_PROVIDER_ERROR;
        else a->persistent_generation = snapshot.generation;
    }
    skac_crypto_zero(&snapshot, sizeof(snapshot));
    return status;
}
skac_result_t skac_owner_admin_replace(skac_owner_admin_t *a,
    const skac_auth_grant_t *grant, skac_auth_record_t *record, uint64_t now)
{
    skac_result_t status = SKAC_INVALID;
    if (!a || !a->initialized || !skac_auth_record_valid(record)) goto done;
    status = SKAC_DENIED;
    if (!a->persistent_generation ||
        skac_auth_validate_grant(&a->auth, grant, SKAC_AUTH_CHANGE, now) != SKAC_AUTH_OK) goto done;
    const uint64_t expected = a->persistent_generation;
    // No login/grant can use the old record while IO is underway or ambiguous.
    // Lock does NOT free a running worker; its actual completion must ACK it.
    skac_auth_lock(&a->auth);
    a->persistent_generation = 0;
    status = skac_owner_save(&a->io, record, expected);
    if (status != SKAC_OK) goto done;
    if (skac_auth_load_record(&a->auth, record) != SKAC_AUTH_OK) {
        status = SKAC_PROVIDER_ERROR;
        goto done;
    }
    a->persistent_generation = expected + 1; // save rejects UINT64_MAX
 done:
    if (record) skac_crypto_zero(record, sizeof(*record));
    return status;
}
