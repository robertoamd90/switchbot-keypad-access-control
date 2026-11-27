// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_AUTH_H
#define SKAC_AUTH_H
#include "skac_crypto.h"
#define SKAC_AUTH_ITERATIONS 600000u
#define SKAC_AUTH_RECORD_VERSION 1u
#define SKAC_AUTH_SESSIONS 4u
#define SKAC_AUTH_ATTEMPTS 5u
#define SKAC_AUTH_WINDOW_MS UINT64_C(60000)
#define SKAC_AUTH_JOB_MS UINT64_C(120000)
#define SKAC_AUTH_IDLE_MS UINT64_C(900000)
#define SKAC_AUTH_ABSOLUTE_MS UINT64_C(3600000)
#define SKAC_AUTH_GRANT_MS UINT64_C(5000)

typedef enum {
    SKAC_AUTH_DENIED = 0, SKAC_AUTH_OK, SKAC_AUTH_INVALID,
    SKAC_AUTH_BUSY, SKAC_AUTH_RATE_LIMITED, SKAC_AUTH_EXPIRED,
    SKAC_AUTH_FULL, SKAC_AUTH_UNAVAILABLE, SKAC_AUTH_CLOCK_ERROR
} skac_auth_status_t;
typedef enum { SKAC_AUTH_READ = 1, SKAC_AUTH_CHANGE = 2 } skac_auth_right_t;
typedef skac_result_t (*skac_auth_random_t)(void *context, uint8_t out[32]);
// These are INTERNAL fixed-memory types, not REST/backup/serialization objects.
// Owner record and worker/result/password objects contain sensitive material.
typedef struct { uint16_t length; uint8_t bytes[SKAC_CRYPTO_PASSWORD_MAX]; } skac_auth_password_t;
typedef struct {
    uint32_t version, iterations;
    uint8_t salt[32], verifier[32];
} skac_auth_record_t;
typedef struct {
    uint64_t id, generation;
    uint32_t version, iterations;
    uint8_t salt[32]; // worker receives no expected verifier
} skac_auth_job_t;
typedef struct {
    uint64_t id, generation;
    skac_auth_status_t status;
    uint8_t derived[32];
} skac_auth_result_t;
typedef struct { uint8_t token[32], csrf[32]; uint64_t expires_ms; } skac_auth_credentials_t;
typedef struct { uint8_t csrf[32]; uint64_t expires_ms; } skac_auth_session_info_t;
typedef struct {
    uint64_t boot_id, generation, serial, valid_until_ms;
    skac_auth_right_t right;
} skac_auth_grant_t;
typedef struct {
    bool used;
    uint64_t serial, created_ms, interactive_ms;
    uint8_t token_hash[32], csrf[32]; // synchronizer nonce, not a bearer credential
} skac_auth_session_t;
typedef struct {
    uint64_t boot_id, generation, next_job, next_session, last_ms;
    bool clock_set, ready, job_active, job_expired;
    uint64_t job_id, job_generation, job_started_ms, window_started_ms;
    uint8_t attempts;
    skac_auth_random_t random;
    void *random_context;
    skac_auth_record_t owner;
    skac_auth_session_t sessions[SKAC_AUTH_SESSIONS];
} skac_auth_t;

// Requires a reviewed platform CSPRNG provider. No default/weak/native RNG
// adapter is supplied. Caller must initialize real crypto under its prerequisites.
skac_auth_status_t skac_auth_init(skac_auth_t *auth, uint64_t boot_id,
    skac_auth_random_t random, void *random_context);
// Strict UTF-8, 15 code points minimum, 128 bytes maximum, no control/NUL ASCII.
// Clears output on failure; input/output must not overlap.
skac_auth_status_t skac_auth_password_set(skac_auth_password_t *out, const uint8_t *text, size_t length);
// Validate internal protected records without loading/installing an owner.
bool skac_auth_record_valid(const skac_auth_record_t *record);
// Creates a SENSITIVE owner record, always wiping the fixed password object.
// No account is installed/persisted by this function.
skac_auth_status_t skac_auth_record_create(skac_auth_password_t *password,
    skac_auth_random_t random, void *context, skac_auth_record_t *out);
// Trusted protected-store/ownership facade ONLY, never an unauthenticated route.
// A corrupt/missing store must call lock, never infer a network-claim permission.
skac_auth_status_t skac_auth_load_record(skac_auth_t *auth, const skac_auth_record_t *record);
void skac_auth_lock(skac_auth_t *auth);
void skac_auth_revoke_all(skac_auth_t *auth);
skac_auth_status_t skac_auth_tick(skac_auth_t *auth, uint64_t now_ms);
// One worker reservation. Timeout/revocation NEVER frees it before worker ACK,
// preventing abandoned requests from queuing more expensive derivations.
skac_auth_status_t skac_auth_begin(skac_auth_t *auth, uint64_t now_ms, skac_auth_job_t *out);
// Run outside the local access task; wipes job/password on EVERY path. Output
// carries derived bytes, not a caller-controlled password-valid boolean.
skac_auth_status_t skac_auth_work(skac_auth_job_t *job, skac_auth_password_t *password,
    skac_auth_result_t *out);
// Owner task compares against CURRENT verifier/generation, mints tokens only
// after verification and always wipes worker result; failed output is zero.
skac_auth_status_t skac_auth_finish(skac_auth_t *auth, skac_auth_result_t *result,
    uint64_t now_ms, skac_auth_credentials_t *out);
// Only worker completion/cancellation supervisor may ACK. Client disconnect
// alone is NOT worker completion and must not free the reservation.
skac_auth_status_t skac_auth_worker_ack(skac_auth_t *auth, uint64_t job_id, uint64_t generation);
// READ never extends interactive idle lifetime. CHANGE requires CSRF and may
// refresh it. HTTPS/origin/cookie parsing are mandatory future facade duties.
skac_auth_status_t skac_auth_authorize(skac_auth_t *auth, const uint8_t token[32],
    const uint8_t csrf[32], skac_auth_right_t right, uint64_t now_ms, skac_auth_grant_t *out);
skac_auth_status_t skac_auth_validate_grant(skac_auth_t *auth, const skac_auth_grant_t *grant,
    skac_auth_right_t required, uint64_t now_ms);
// Protected same-origin HTTPS session-info response may recover the CSRF nonce
// after page reload; never export/log it or expose this without cookie auth.
skac_auth_status_t skac_auth_session_info(skac_auth_t *auth, const uint8_t token[32],
    uint64_t now_ms, skac_auth_session_info_t *out);
skac_auth_status_t skac_auth_logout(skac_auth_t *auth, const uint8_t token[32],
    const uint8_t csrf[32], uint64_t now_ms);
#endif
