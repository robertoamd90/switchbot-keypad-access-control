// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// RFC7914 section 11 vector-data notice (SKAC code is independently authored):
// Copyright (c) 2016 IETF Trust and the persons identified as authors of the code.
// All rights reserved.
// Redistribution and use in source and binary forms, with or without
// modification, is permitted pursuant to, and subject to the license terms
// contained in, the Revised BSD License set forth in Section 4.c of the IETF
// Trust's Legal Provisions Relating to IETF Documents
// (https://trustee.ietf.org/license-info).
#include "skac_crypto.h"
#include "psa/crypto.h"
#include "mbedtls/constant_time.h"
#include "mbedtls/platform_util.h"

void skac_crypto_zero(void *memory, size_t length)
{
    if (memory && length) mbedtls_platform_zeroize(memory, length);
}
bool skac_crypto_equal(const uint8_t *a, const uint8_t *b, size_t length)
{
    return a && b && length && length <= SKAC_CRYPTO_SPAN_MAX &&
        mbedtls_ct_memcmp(a, b, length) == 0;
}
bool skac_crypto_equal32(const uint8_t a[32], const uint8_t b[32])
{
    return skac_crypto_equal(a, b, 32);
}
skac_result_t skac_crypto_init(void)
{
    return psa_crypto_init() == PSA_SUCCESS ? SKAC_OK : SKAC_PROVIDER_ERROR;
}
skac_result_t skac_crypto_sha256(const uint8_t *input, size_t length, uint8_t out[32])
{
    if (!out) return SKAC_INVALID;
    skac_crypto_zero(out, 32);
    if ((!input && length) || length > SKAC_CRYPTO_SPAN_MAX) return SKAC_INVALID;
    static const uint8_t empty = 0;
    size_t written = 0;
    const psa_status_t status = psa_hash_compute(PSA_ALG_SHA_256,
        input ? input : &empty, length, out, 32, &written);
    if (status != PSA_SUCCESS || written != 32) {
        skac_crypto_zero(out, 32);
        return SKAC_PROVIDER_ERROR;
    }
    return SKAC_OK;
}
skac_result_t skac_crypto_pbkdf2_sha256(const uint8_t *password, size_t password_length,
    const uint8_t *salt, size_t salt_length, uint32_t iterations, uint8_t out[32])
{
    if (!out) return SKAC_INVALID;
    skac_crypto_zero(out, 32);
    if ((!password && password_length) || (!salt && salt_length) ||
        password_length > SKAC_CRYPTO_PASSWORD_MAX || salt_length > SKAC_CRYPTO_SALT_MAX ||
        !iterations || iterations > SKAC_CRYPTO_ITERATIONS_MAX) return SKAC_INVALID;
    static const uint8_t empty = 0;
    psa_key_derivation_operation_t operation = PSA_KEY_DERIVATION_OPERATION_INIT;
    psa_status_t status = psa_key_derivation_setup(&operation, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256));
    if (status == PSA_SUCCESS) status = psa_key_derivation_input_integer(&operation,
        PSA_KEY_DERIVATION_INPUT_COST, iterations);
    if (status == PSA_SUCCESS) status = psa_key_derivation_input_bytes(&operation,
        PSA_KEY_DERIVATION_INPUT_SALT, salt ? salt : &empty, salt_length);
    if (status == PSA_SUCCESS) status = psa_key_derivation_input_bytes(&operation,
        PSA_KEY_DERIVATION_INPUT_PASSWORD, password ? password : &empty, password_length);
    if (status == PSA_SUCCESS) status = psa_key_derivation_output_bytes(&operation, out, 32);
    const psa_status_t cleanup = psa_key_derivation_abort(&operation);
    if (status != PSA_SUCCESS || cleanup != PSA_SUCCESS) {
        skac_crypto_zero(out, 32);
        return SKAC_PROVIDER_ERROR;
    }
    return SKAC_OK;
}
skac_result_t skac_crypto_selftest(void)
{
    // Public expected bytes: SHA256("abc") and prefix of RFC7914 section 11,
    // PBKDF2-HMAC-SHA256("passwd", "salt", 1, 64). No account/key material.
    static const uint8_t hash[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
    };
    static const uint8_t derived[32] = {
        0x55,0xac,0x04,0x6e,0x56,0xe3,0x08,0x9f,0xec,0x16,0x91,0xc2,0x25,0x44,0xb6,0x05,
        0xf9,0x41,0x85,0x21,0x6d,0xde,0x04,0x65,0xe6,0x8b,0x9d,0x57,0xc2,0x0d,0xac,0xbc
    };
    uint8_t out[32];
    skac_result_t result = skac_crypto_sha256((const uint8_t *)"abc", 3, out);
    if (result == SKAC_OK && !skac_crypto_equal32(out, hash)) result = SKAC_CORRUPT;
    if (result == SKAC_OK) result = skac_crypto_pbkdf2_sha256(
        (const uint8_t *)"passwd", 6, (const uint8_t *)"salt", 4, 1, out);
    if (result == SKAC_OK && !skac_crypto_equal32(out, derived)) result = SKAC_CORRUPT;
    skac_crypto_zero(out, sizeof(out));
    return result;
}
