// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_CRYPTO_H
#define SKAC_CRYPTO_H
#include "skac_config.h"
#define SKAC_CRYPTO_HASH_SIZE 32u
#define SKAC_CRYPTO_PASSWORD_MAX 128u
#define SKAC_CRYPTO_SALT_MAX 64u
#define SKAC_CRYPTO_ITERATIONS_MAX 1200000u
#define SKAC_CRYPTO_SPAN_MAX 4096u

// Native caller must establish documented entropy prerequisites before PSA init.
// This component supplies NO random-byte adapter and NO entropy-ready flag.
skac_result_t skac_crypto_init(void);
// Bounded one-shot helpers. Inputs/output must not alias. Output is cleared on
// error. Primitive KDF supports public test-vector costs; auth policy must enforce
// its own reviewed high work factor, salt size and password requirements.
skac_result_t skac_crypto_sha256(const uint8_t *input, size_t length, uint8_t out[32]);
skac_result_t skac_crypto_pbkdf2_sha256(const uint8_t *password, size_t password_length,
    const uint8_t *salt, size_t salt_length, uint32_t iterations, uint8_t out[32]);
// Fixed-public-length constant-time library comparison, rejects zero/oversize.
bool skac_crypto_equal(const uint8_t *a, const uint8_t *b, size_t length);
bool skac_crypto_equal32(const uint8_t a[32], const uint8_t b[32]);
void skac_crypto_zero(void *memory, size_t length);
// Tests SHA256 and first 32 bytes of RFC7914 PBKDF2 vector c=1. Does not test
// entropy quality, native password cost, AES/session security or physical outputs.
skac_result_t skac_crypto_selftest(void);
#endif
