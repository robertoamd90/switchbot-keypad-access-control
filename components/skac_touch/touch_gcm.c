// SPDX-License-Identifier: GPL-3.0-only
#include "skac_touch.h"
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include "mbedtls/private/gcm.h"
#include <string.h>

// IDF 6.0.3 pins this private library interface. PSA rejects the manufacturer's
// two-byte tag size; compute the full library tag and verify its prefix here.
// No authored AES/GHASH primitive and no unauthenticated plaintext API.
static int crypt(const uint8_t key[16], const uint8_t nonce[12], int mode,
                 const uint8_t *input, size_t length, uint8_t output[16], uint8_t tag[16])
{
    mbedtls_gcm_context context;
    mbedtls_gcm_init(&context);
    int result = mbedtls_gcm_setkey(&context, MBEDTLS_CIPHER_ID_AES, key, 128);
    if (!result) result = mbedtls_gcm_crypt_and_tag(&context, mode, length,
        nonce, 12, NULL, 0, input, output, 16, tag);
    mbedtls_gcm_free(&context);
    return result;
}

skac_result_t skac_touch_seal(const uint8_t key[16], const uint8_t nonce[12],
    const uint8_t *plain, size_t length, uint8_t cipher[16], uint8_t tag[2])
{
    if (cipher) skac_crypto_zero(cipher,16);
    if (tag) skac_crypto_zero(tag,2);
    if (!key || !nonce || !plain || !length || length>16 || !cipher || !tag)
        return SKAC_INVALID;
    uint8_t full_tag[16];
    const int result=crypt(key,nonce,MBEDTLS_GCM_ENCRYPT,plain,length,cipher,full_tag);
    if (!result) memcpy(tag,full_tag,2);
    else skac_crypto_zero(cipher,16);
    skac_crypto_zero(full_tag,sizeof(full_tag));
    return result ? SKAC_PROVIDER_ERROR : SKAC_OK;
}

skac_result_t skac_touch_open(const uint8_t key[16], const uint8_t nonce[12],
    const uint8_t *cipher, size_t length, const uint8_t tag[2], uint8_t plain[16])
{
    if (plain) skac_crypto_zero(plain,16);
    if (!key || !nonce || !cipher || !length || length>16 || !tag || !plain)
        return SKAC_INVALID;
    uint8_t candidate[16]={0}, full_tag[16]={0};
    const int result=crypt(key,nonce,MBEDTLS_GCM_DECRYPT,cipher,length,candidate,full_tag);
    const bool valid=!result && skac_crypto_equal(full_tag,tag,2);
    if (valid) memcpy(plain,candidate,length);
    skac_crypto_zero(candidate,sizeof(candidate));
    skac_crypto_zero(full_tag,sizeof(full_tag));
    return result ? SKAC_PROVIDER_ERROR : valid ? SKAC_OK : SKAC_DENIED;
}
