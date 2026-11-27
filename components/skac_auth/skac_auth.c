// SPDX-License-Identifier: GPL-3.0-only
#include "skac_auth.h"
#include <string.h>

static bool nonzero(const uint8_t p[32])
{
    static const uint8_t zero[32] = {0};
    return !skac_crypto_equal32(p, zero);
}
bool skac_auth_record_valid(const skac_auth_record_t *r)
{
    return r && r->version == SKAC_AUTH_RECORD_VERSION &&
        r->iterations >= SKAC_AUTH_ITERATIONS && r->iterations <= SKAC_CRYPTO_ITERATIONS_MAX &&
        nonzero(r->salt) && nonzero(r->verifier);
}
static bool password_valid(const skac_auth_password_t *p)
{
    if (!p || !p->length || p->length > SKAC_CRYPTO_PASSWORD_MAX) return false;
    size_t count = 0;
    for (size_t i = 0; i < p->length;) {
        const uint8_t first = p->bytes[i++];
        uint32_t code, minimum;
        size_t extra;
        if (first < 0x80) {
            if (first < 0x20 || first == 0x7f) return false;
            code = first; minimum = 0; extra = 0;
        } else if (first >= 0xc2 && first <= 0xdf) {
            code = first & 0x1fu; minimum = 0x80; extra = 1;
        } else if (first >= 0xe0 && first <= 0xef) {
            code = first & 0x0fu; minimum = 0x800; extra = 2;
        } else if (first >= 0xf0 && first <= 0xf4) {
            code = first & 0x07u; minimum = 0x10000; extra = 3;
        } else return false;
        if (extra > (size_t)p->length - i) return false;
        for (size_t j = 0; j < extra; ++j) {
            const uint8_t ch = p->bytes[i++];
            if ((ch & 0xc0u) != 0x80u) return false;
            code = (code << 6) | (ch & 0x3fu);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return false;
        ++count;
    }
    return count >= 15;
}
skac_auth_status_t skac_auth_password_set(skac_auth_password_t *out, const uint8_t *text, size_t n)
{
    if (!out) return SKAC_AUTH_INVALID;
    skac_crypto_zero(out, sizeof(*out));
    if (!text || n > SKAC_CRYPTO_PASSWORD_MAX) return SKAC_AUTH_INVALID;
    out->length = (uint16_t)n;
    memcpy(out->bytes, text, n);
    if (password_valid(out)) return SKAC_AUTH_OK;
    skac_crypto_zero(out, sizeof(*out));
    return SKAC_AUTH_INVALID;
}
skac_auth_status_t skac_auth_record_create(skac_auth_password_t *password,
    skac_auth_random_t random, void *context, skac_auth_record_t *out)
{
    skac_auth_status_t status = SKAC_AUTH_INVALID;
    if (out) skac_crypto_zero(out, sizeof(*out));
    if (out && random && password_valid(password)) {
        out->version = SKAC_AUTH_RECORD_VERSION;
        out->iterations = SKAC_AUTH_ITERATIONS;
        if (random(context, out->salt) == SKAC_OK && nonzero(out->salt) &&
            skac_crypto_pbkdf2_sha256(password->bytes, password->length, out->salt, 32,
                out->iterations, out->verifier) == SKAC_OK && skac_auth_record_valid(out)) status = SKAC_AUTH_OK;
        else status = SKAC_AUTH_UNAVAILABLE;
    }
    if (password) skac_crypto_zero(password, sizeof(*password));
    if (out && status != SKAC_AUTH_OK) skac_crypto_zero(out, sizeof(*out));
    return status;
}
skac_auth_status_t skac_auth_init(skac_auth_t *a, uint64_t boot,
    skac_auth_random_t random, void *context)
{
    if (!a) return SKAC_AUTH_INVALID;
    skac_crypto_zero(a, sizeof(*a));
    if (!boot || !random) return SKAC_AUTH_INVALID;
    a->boot_id = boot; a->generation = 1;
    a->random = random; a->random_context = context;
    return SKAC_AUTH_OK;
}
void skac_auth_revoke_all(skac_auth_t *a)
{
    if (!a) return;
    skac_crypto_zero(a->sessions, sizeof(a->sessions));
    if (a->job_active) a->job_expired = true; // worker still owns reservation
    if (a->generation != UINT64_MAX) ++a->generation;
    else { a->ready = false; skac_crypto_zero(&a->owner, sizeof(a->owner)); }
}
void skac_auth_lock(skac_auth_t *a)
{
    if (!a) return;
    skac_auth_revoke_all(a);
    a->ready = false;
    skac_crypto_zero(&a->owner, sizeof(a->owner));
}
skac_auth_status_t skac_auth_load_record(skac_auth_t *a, const skac_auth_record_t *record)
{
    if (!a || !a->boot_id || !skac_auth_record_valid(record)) return SKAC_AUTH_INVALID;
    if (a->generation == UINT64_MAX) { skac_auth_lock(a); return SKAC_AUTH_UNAVAILABLE; }
    skac_auth_revoke_all(a);
    a->owner = *record;
    a->ready = true;
    return SKAC_AUTH_OK;
}
static bool session_expired(const skac_auth_session_t *s, uint64_t now)
{
    return now < s->created_ms || now < s->interactive_ms ||
        now - s->created_ms >= SKAC_AUTH_ABSOLUTE_MS || now - s->interactive_ms >= SKAC_AUTH_IDLE_MS;
}
skac_auth_status_t skac_auth_tick(skac_auth_t *a, uint64_t now)
{
    if (!a || !a->boot_id) return SKAC_AUTH_INVALID;
    if (a->clock_set && now < a->last_ms) { skac_auth_lock(a); return SKAC_AUTH_CLOCK_ERROR; }
    a->clock_set = true; a->last_ms = now;
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i)
        if (a->sessions[i].used && session_expired(&a->sessions[i], now))
            skac_crypto_zero(&a->sessions[i], sizeof(a->sessions[i]));
    if (a->job_active && now - a->job_started_ms >= SKAC_AUTH_JOB_MS) a->job_expired = true;
    return SKAC_AUTH_OK;
}
static size_t free_slot(const skac_auth_t *a)
{
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i) if (!a->sessions[i].used) return i;
    return SKAC_AUTH_SESSIONS;
}
skac_auth_status_t skac_auth_begin(skac_auth_t *a, uint64_t now, skac_auth_job_t *out)
{
    if (!out) return SKAC_AUTH_INVALID;
    skac_crypto_zero(out, sizeof(*out));
    const skac_auth_status_t clock = skac_auth_tick(a, now);
    if (clock != SKAC_AUTH_OK) return clock;
    if (!a->ready) return SKAC_AUTH_UNAVAILABLE;
    if (a->job_active) return SKAC_AUTH_BUSY;
    if (free_slot(a) == SKAC_AUTH_SESSIONS) return SKAC_AUTH_FULL;
    if (!a->attempts || now - a->window_started_ms >= SKAC_AUTH_WINDOW_MS) {
        a->attempts = 0; a->window_started_ms = now;
    }
    if (a->attempts >= SKAC_AUTH_ATTEMPTS) return SKAC_AUTH_RATE_LIMITED;
    if (a->next_job == UINT64_MAX) { skac_auth_lock(a); return SKAC_AUTH_UNAVAILABLE; }
    ++a->attempts;
    a->job_active = true; a->job_expired = false;
    a->job_id = ++a->next_job; a->job_generation = a->generation; a->job_started_ms = now;
    *out = (skac_auth_job_t){.id=a->job_id, .generation=a->generation,
        .version=a->owner.version, .iterations=a->owner.iterations};
    memcpy(out->salt, a->owner.salt, sizeof(out->salt));
    return SKAC_AUTH_OK;
}
skac_auth_status_t skac_auth_work(skac_auth_job_t *job, skac_auth_password_t *password,
    skac_auth_result_t *out)
{
    skac_auth_status_t status = SKAC_AUTH_INVALID;
    if (out) skac_crypto_zero(out, sizeof(*out));
    if (out && job) {
        out->id = job->id; out->generation = job->generation;
        if (!job->id || !job->generation || job->version != SKAC_AUTH_RECORD_VERSION ||
            job->iterations < SKAC_AUTH_ITERATIONS || job->iterations > SKAC_CRYPTO_ITERATIONS_MAX ||
            !nonzero(job->salt)) status = SKAC_AUTH_UNAVAILABLE;
        else if (!password_valid(password)) status = SKAC_AUTH_DENIED;
        else status = skac_crypto_pbkdf2_sha256(password->bytes, password->length,
            job->salt, 32, job->iterations, out->derived) == SKAC_OK ? SKAC_AUTH_OK : SKAC_AUTH_UNAVAILABLE;
        out->status = status;
    }
    if (job) skac_crypto_zero(job, sizeof(*job));
    if (password) skac_crypto_zero(password, sizeof(*password));
    return status;
}
skac_auth_status_t skac_auth_worker_ack(skac_auth_t *a, uint64_t id, uint64_t generation)
{
    if (!a || !a->job_active || a->job_id != id || a->job_generation != generation) return SKAC_AUTH_DENIED;
    a->job_active = false; a->job_expired = false;
    a->job_id = 0; a->job_generation = 0; a->job_started_ms = 0;
    return SKAC_AUTH_OK;
}
static skac_auth_status_t mint_session(skac_auth_t *a, uint64_t now, skac_auth_credentials_t *out)
{
    const size_t slot = free_slot(a);
    if (slot == SKAC_AUTH_SESSIONS) return SKAC_AUTH_FULL;
    if (now > UINT64_MAX - SKAC_AUTH_ABSOLUTE_MS || a->next_session == UINT64_MAX)
        return SKAC_AUTH_UNAVAILABLE;
    uint8_t token_hash[32], csrf_hash[32];
    skac_auth_status_t status = SKAC_AUTH_UNAVAILABLE;
    if (a->random(a->random_context, out->token) != SKAC_OK ||
        a->random(a->random_context, out->csrf) != SKAC_OK ||
        !nonzero(out->token) || !nonzero(out->csrf) || skac_crypto_equal32(out->token, out->csrf)) goto cleanup;
    if (skac_crypto_sha256(out->token, 32, token_hash) != SKAC_OK ||
        skac_crypto_sha256(out->csrf, 32, csrf_hash) != SKAC_OK) goto cleanup;
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i)
        if (a->sessions[i].used && (skac_crypto_equal32(token_hash, a->sessions[i].token_hash) ||
            skac_crypto_equal32(csrf_hash, a->sessions[i].token_hash) ||
            skac_crypto_equal32(out->token, a->sessions[i].csrf) ||
            skac_crypto_equal32(out->csrf, a->sessions[i].csrf))) goto cleanup;
    skac_auth_session_t *s = &a->sessions[slot];
    skac_crypto_zero(s, sizeof(*s));
    s->used = true; s->serial = ++a->next_session;
    s->created_ms = now; s->interactive_ms = now;
    memcpy(s->token_hash, token_hash, 32); memcpy(s->csrf, out->csrf, 32);
    out->expires_ms = now + SKAC_AUTH_IDLE_MS;
    status = SKAC_AUTH_OK;
cleanup:
    skac_crypto_zero(token_hash, sizeof(token_hash)); skac_crypto_zero(csrf_hash, sizeof(csrf_hash));
    return status;
}
skac_auth_status_t skac_auth_finish(skac_auth_t *a, skac_auth_result_t *result,
    uint64_t now, skac_auth_credentials_t *out)
{
    if (out) skac_crypto_zero(out, sizeof(*out));
    skac_auth_status_t status = SKAC_AUTH_INVALID;
    if (!a || !result) goto done;
    status = skac_auth_tick(a, now);
    const bool match = a->job_active && a->job_id == result->id && a->job_generation == result->generation;
    const bool expired = a->job_expired;
    if (match) (void)skac_auth_worker_ack(a, result->id, result->generation);
    if (!out) { status = SKAC_AUTH_INVALID; goto done; }
    if (status != SKAC_AUTH_OK) goto done;
    if (!match) { status = SKAC_AUTH_DENIED; goto done; }
    if (expired || !a->ready || result->generation != a->generation) { status = SKAC_AUTH_EXPIRED; goto done; }
    if (result->status != SKAC_AUTH_OK) {
        status = result->status == SKAC_AUTH_UNAVAILABLE ? SKAC_AUTH_UNAVAILABLE : SKAC_AUTH_DENIED;
        goto done;
    }
    if (!skac_crypto_equal32(result->derived, a->owner.verifier)) { status = SKAC_AUTH_DENIED; goto done; }
    status = mint_session(a, now, out);
done:
    if (result) skac_crypto_zero(result, sizeof(*result));
    if (status != SKAC_AUTH_OK && out) skac_crypto_zero(out, sizeof(*out));
    if (status == SKAC_AUTH_UNAVAILABLE && a) skac_auth_lock(a);
    return status;
}
static uint64_t session_deadline(const skac_auth_session_t *s)
{
    uint64_t end = s->created_ms + SKAC_AUTH_ABSOLUTE_MS; // guarded on creation
    const uint64_t idle = s->interactive_ms > UINT64_MAX - SKAC_AUTH_IDLE_MS ? UINT64_MAX : s->interactive_ms + SKAC_AUTH_IDLE_MS;
    if (idle < end) end = idle;
    return end;
}
skac_auth_status_t skac_auth_authorize(skac_auth_t *a, const uint8_t token[32],
    const uint8_t csrf[32], skac_auth_right_t right, uint64_t now, skac_auth_grant_t *out)
{
    if (!out) return SKAC_AUTH_INVALID;
    skac_crypto_zero(out, sizeof(*out));
    const skac_auth_status_t clock = skac_auth_tick(a, now);
    if (clock != SKAC_AUTH_OK) return clock;
    if (!a->ready || !token || (right != SKAC_AUTH_READ && right != SKAC_AUTH_CHANGE) ||
        (right == SKAC_AUTH_CHANGE && !csrf)) return SKAC_AUTH_DENIED;
    uint8_t token_hash[32];
    if (skac_crypto_sha256(token, 32, token_hash) != SKAC_OK) { skac_auth_lock(a); return SKAC_AUTH_UNAVAILABLE; }
    size_t index = SKAC_AUTH_SESSIONS;
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i) {
        const bool match = skac_crypto_equal32(token_hash, a->sessions[i].token_hash);
        if (a->sessions[i].used && match) index = i;
    }
    skac_crypto_zero(token_hash, sizeof(token_hash));
    if (index == SKAC_AUTH_SESSIONS) return SKAC_AUTH_DENIED;
    skac_auth_session_t *s = &a->sessions[index];
    if (right == SKAC_AUTH_CHANGE) {
        const bool valid = skac_crypto_equal32(csrf, s->csrf);
        if (!valid) return SKAC_AUTH_DENIED;
        s->interactive_ms = now;
    }
    uint64_t remaining = session_deadline(s) - now;
    if (remaining > SKAC_AUTH_GRANT_MS) remaining = SKAC_AUTH_GRANT_MS;
    out->boot_id = a->boot_id; out->generation = a->generation;
    out->serial = s->serial; out->valid_until_ms = now + remaining; out->right = right;
    return SKAC_AUTH_OK;
}
skac_auth_status_t skac_auth_validate_grant(skac_auth_t *a, const skac_auth_grant_t *grant,
    skac_auth_right_t required, uint64_t now)
{
    const skac_auth_status_t clock = skac_auth_tick(a, now);
    if (clock != SKAC_AUTH_OK) return clock;
    if (!a->ready || !grant || grant->boot_id != a->boot_id || grant->generation != a->generation ||
        now >= grant->valid_until_ms || (required != SKAC_AUTH_READ && required != SKAC_AUTH_CHANGE) ||
        (grant->right != SKAC_AUTH_READ && grant->right != SKAC_AUTH_CHANGE) ||
        (required == SKAC_AUTH_CHANGE && grant->right != SKAC_AUTH_CHANGE)) return SKAC_AUTH_DENIED;
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i)
        if (a->sessions[i].used && a->sessions[i].serial == grant->serial) return SKAC_AUTH_OK;
    return SKAC_AUTH_DENIED;
}
skac_auth_status_t skac_auth_session_info(skac_auth_t *a, const uint8_t token[32],
    uint64_t now, skac_auth_session_info_t *out)
{
    if (!out) return SKAC_AUTH_INVALID;
    skac_crypto_zero(out, sizeof(*out));
    skac_auth_grant_t grant;
    const skac_auth_status_t status = skac_auth_authorize(a, token, NULL, SKAC_AUTH_READ, now, &grant);
    if (status != SKAC_AUTH_OK) return status;
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i)
        if (a->sessions[i].used && a->sessions[i].serial == grant.serial) {
            memcpy(out->csrf, a->sessions[i].csrf, 32);
            out->expires_ms = session_deadline(&a->sessions[i]);
            skac_crypto_zero(&grant, sizeof(grant));
            return SKAC_AUTH_OK;
        }
    skac_crypto_zero(&grant, sizeof(grant));
    return SKAC_AUTH_DENIED;
}
skac_auth_status_t skac_auth_logout(skac_auth_t *a, const uint8_t token[32], const uint8_t csrf[32], uint64_t now)
{
    skac_auth_grant_t grant;
    const skac_auth_status_t status = skac_auth_authorize(a, token, csrf, SKAC_AUTH_CHANGE, now, &grant);
    if (status != SKAC_AUTH_OK) return status;
    for (size_t i = 0; i < SKAC_AUTH_SESSIONS; ++i)
        if (a->sessions[i].used && a->sessions[i].serial == grant.serial)
            skac_crypto_zero(&a->sessions[i], sizeof(a->sessions[i]));
    skac_crypto_zero(&grant, sizeof(grant));
    return SKAC_AUTH_OK;
}
