// SPDX-License-Identifier: GPL-3.0-only
#include "skac_owner_admin.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
// Synthetic storage/records/worker completions only. Actual derivation is tested
// separately in test_auth; no passwords, native encryption or physical IO here.
typedef struct {
    bool protected, exists, fail_before, fail_after, bad_readback, corrupt_after, unprotect_after;
    unsigned writes, random;
    uint8_t blob[SKAC_OWNER_WIRE_SIZE];
    skac_owner_admin_t *admin;
} fixture_t;
static skac_result_t protection(void *ctx)
{
    return ((fixture_t *)ctx)->protected ? SKAC_OK : SKAC_UNSUPPORTED;
}
static skac_result_t read_blob(void *ctx, uint8_t *out, size_t cap, size_t *n)
{
    fixture_t *f = ctx;
    if (!f->exists) return SKAC_NOT_FOUND;
    assert(cap >= sizeof(f->blob));
    memcpy(out, f->blob, sizeof(f->blob)); *n = sizeof(f->blob);
    if (f->bad_readback) out[0] ^= 1u;
    return SKAC_OK;
}
static skac_result_t write_blob(void *ctx, const uint8_t *data, size_t n)
{
    fixture_t *f = ctx;
    if (f->admin) {
        assert(!f->admin->auth.ready && !f->admin->persistent_generation);
        for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i) assert(!f->admin->auth.sessions[i].used);
        if (f->admin->auth.job_active) assert(f->admin->auth.job_expired);
    }
    ++f->writes;
    if (f->fail_before) return SKAC_STORAGE_ERROR;
    assert(n == sizeof(f->blob)); memcpy(f->blob, data, n); f->exists = true;
    if (f->corrupt_after) f->bad_readback = true;
    if (f->unprotect_after) f->protected = false;
    return f->fail_after ? SKAC_STORAGE_ERROR : SKAC_OK;
}
static skac_result_t random_bytes(void *ctx, uint8_t out[32])
{
    fixture_t *f = ctx;
    memset(out, (int)++f->random, 32);
    return SKAC_OK;
}
static skac_auth_record_t record(uint8_t value)
{
    skac_auth_record_t r = {.version=1, .iterations=SKAC_AUTH_ITERATIONS};
    memset(r.salt, value, 32); memset(r.verifier, (int)value+1, 32);
    return r;
}
static bool zero(const void *data, size_t n)
{
    const uint8_t *p = data;
    for (size_t i = 0; i < n; ++i) if (p[i]) return false;
    return true;
}
static void setup(fixture_t *f, skac_owner_admin_t *a)
{
    memset(f, 0, sizeof(*f)); f->protected = true; f->random = 20;
    skac_owner_io_t io = {.context=f, .protection=protection, .read=read_blob, .write=write_blob};
    skac_auth_record_t r = record(7);
    assert(skac_owner_save(&io, &r, 0) == SKAC_OK); // trusted fixture, not claiming
    assert(skac_owner_admin_init(a, &io, 44, random_bytes, f) == SKAC_OK);
    assert(!a->auth.ready);
    assert(skac_owner_admin_reload(a) == SKAC_OK && a->persistent_generation == 1);
    f->admin = a;
}
static skac_auth_credentials_t login(skac_owner_admin_t *a, uint64_t now)
{
    skac_auth_job_t job;
    assert(skac_auth_begin(&a->auth, now, &job) == SKAC_AUTH_OK);
    skac_auth_result_t result = {.id=job.id, .generation=job.generation, .status=SKAC_AUTH_OK};
    memcpy(result.derived, a->auth.owner.verifier, 32); // explicit state-only fixture
    skac_auth_credentials_t credentials;
    assert(skac_auth_finish(&a->auth, &result, now, &credentials) == SKAC_AUTH_OK);
    return credentials;
}
static skac_auth_grant_t grant(skac_owner_admin_t *a, const skac_auth_credentials_t *c, uint64_t now)
{
    skac_auth_grant_t g;
    assert(skac_auth_authorize(&a->auth, c->token, c->csrf, SKAC_AUTH_CHANGE, now, &g) == SKAC_AUTH_OK);
    return g;
}
int main(void)
{
    assert(skac_crypto_init() == SKAC_OK);
    fixture_t f; skac_owner_admin_t a;
    setup(&f, &a);
    skac_auth_credentials_t c = login(&a, 0);
    skac_auth_grant_t g = grant(&a, &c, 0);
    skac_auth_record_t replacement = record(9);
    assert(skac_owner_admin_replace(&a, NULL, &replacement, 0) == SKAC_DENIED);
    assert(zero(&replacement, sizeof(replacement)) && f.writes == 1 && a.auth.ready);
    replacement = record(9);
    skac_auth_grant_t read = g; read.right = SKAC_AUTH_READ;
    assert(skac_owner_admin_replace(&a, &read, &replacement, 0) == SKAC_DENIED);
    replacement = record(9);
    assert(skac_owner_admin_replace(&a, &g, &replacement, SKAC_AUTH_GRANT_MS) == SKAC_DENIED);
    assert(f.writes == 1 && a.auth.ready && zero(&replacement, sizeof(replacement)));
    g = grant(&a, &c, SKAC_AUTH_GRANT_MS);
    replacement = record(9); replacement.iterations = 1;
    assert(skac_owner_admin_replace(&a, &g, &replacement, SKAC_AUTH_GRANT_MS) == SKAC_INVALID);
    assert(f.writes == 1 && a.auth.ready && zero(&replacement, sizeof(replacement)));
    // Live worker survives revocation as an occupied but expired reservation.
    skac_auth_job_t pending;
    assert(skac_auth_begin(&a.auth, SKAC_AUTH_GRANT_MS, &pending) == SKAC_AUTH_OK);
    replacement = record(9);
    assert(skac_owner_admin_replace(&a, &g, &replacement, SKAC_AUTH_GRANT_MS) == SKAC_OK);
    assert(zero(&replacement, sizeof(replacement)) && a.persistent_generation == 2 && a.auth.ready);
    assert(a.auth.owner.salt[0] == 9 && a.auth.job_active && a.auth.job_expired);
    assert(skac_auth_validate_grant(&a.auth, &g, SKAC_AUTH_CHANGE, SKAC_AUTH_GRANT_MS) == SKAC_AUTH_DENIED);
    skac_auth_result_t stale = {.id=pending.id, .generation=pending.generation, .status=SKAC_AUTH_OK};
    memset(stale.derived, 8, 32);
    assert(skac_auth_finish(&a.auth, &stale, SKAC_AUTH_GRANT_MS, &c) == SKAC_AUTH_EXPIRED);
    assert(!a.auth.job_active && zero(&c, sizeof(c)));
    // Failures before/after commit both revoke and remain closed until reload.
    for (unsigned after = 0; after < 2; ++after) {
        setup(&f, &a); c = login(&a, 0); g = grant(&a, &c, 0);
        f.fail_before = !after; f.fail_after = after != 0;
        replacement = record(9);
        assert(skac_owner_admin_replace(&a, &g, &replacement, 0) == SKAC_STORAGE_ERROR);
        assert(!a.auth.ready && !a.persistent_generation && zero(&replacement, sizeof(replacement)));
        skac_auth_job_t no_job;
        assert(skac_auth_begin(&a.auth, 0, &no_job) == SKAC_AUTH_UNAVAILABLE);
        f.fail_before = false; f.fail_after = false;
        assert(skac_owner_admin_reload(&a) == SKAC_OK);
        assert(a.persistent_generation == (after ? 2u : 1u));
        assert(a.auth.owner.salt[0] == (after ? 9u : 7u));
        assert(skac_auth_validate_grant(&a.auth, &g, SKAC_AUTH_CHANGE, 0) == SKAC_AUTH_DENIED);
        assert(a.auth.attempts == 1); // reload does not reset rate window
    }
    // Durable replacement followed by bad readback/protection loss stays closed.
    for (unsigned kind = 0; kind < 2; ++kind) {
        setup(&f, &a); c = login(&a, 0); g = grant(&a, &c, 0);
        f.corrupt_after = kind == 0; f.unprotect_after = kind == 1;
        replacement = record(9);
        assert(skac_owner_admin_replace(&a, &g, &replacement, 0) ==
            (kind == 0 ? SKAC_CORRUPT : SKAC_UNSUPPORTED));
        assert(!a.auth.ready && !a.persistent_generation && zero(&replacement, sizeof(replacement)));
        f.bad_readback = false; f.protected = true;
        assert(skac_owner_admin_reload(&a) == SKAC_OK && a.persistent_generation == 2);
        assert(a.auth.owner.salt[0] == 9);
    }
    // A concurrent trusted writer causes CAS conflict, no stale in-memory login.
    setup(&f, &a); c = login(&a, 0); g = grant(&a, &c, 0);
    replacement = record(10); f.admin = NULL;
    assert(skac_owner_save(&a.io, &replacement, 1) == SKAC_OK); f.admin = &a;
    replacement = record(9);
    assert(skac_owner_admin_replace(&a, &g, &replacement, 0) == SKAC_CONFLICT);
    assert(!a.auth.ready && !a.persistent_generation && f.writes == 2);
    assert(skac_owner_admin_reload(&a) == SKAC_OK && a.auth.owner.salt[0] == 10);
    // Missing/corrupt/unprotected state never opens claiming or preserves session.
    for (unsigned kind = 0; kind < 3; ++kind) {
        setup(&f, &a); c = login(&a, 0); g = grant(&a, &c, 0);
        if (kind == 0) f.exists = false;
        if (kind == 1) f.blob[0] ^= 1u;
        if (kind == 2) f.protected = false;
        const skac_result_t status = skac_owner_admin_reload(&a);
        assert(status == (kind == 0 ? SKAC_NOT_FOUND : kind == 1 ? SKAC_CORRUPT : SKAC_UNSUPPORTED));
        assert(!a.auth.ready && !a.persistent_generation);
        assert(zero(&a.auth.owner, sizeof(a.auth.owner)));
        assert(skac_auth_validate_grant(&a.auth, &g, SKAC_AUTH_CHANGE, 0) == SKAC_AUTH_DENIED);
    }
    assert(skac_owner_admin_reload(NULL) == SKAC_INVALID);
    assert(skac_owner_admin_init(NULL, NULL, 0, NULL, NULL) == SKAC_INVALID);
    printf("owner/admin coordination passed; state size %zu bytes (host)\n", sizeof(a));
}
