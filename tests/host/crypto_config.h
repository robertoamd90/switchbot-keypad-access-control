// SPDX-License-Identifier: GPL-3.0-only
// Host test feature selection for the exact external SDK crypto source.
// Native IDF uses its own reviewed sdkconfig/crypto configuration.
#ifndef SKAC_HOST_CRYPTO_CONFIG_H
#define SKAC_HOST_CRYPTO_CONFIG_H
#define TF_PSA_CRYPTO_CONFIG_VERSION 0x01000000
#define PSA_WANT_ALG_SHA_256 1
#define PSA_WANT_ALG_GCM 1
#define PSA_WANT_KEY_TYPE_AES 1
#define MBEDTLS_SELF_TEST
#define PSA_WANT_ALG_HMAC 1
#define PSA_WANT_ALG_PBKDF2_HMAC 1
#define PSA_WANT_KEY_TYPE_HMAC 1
#define PSA_WANT_KEY_TYPE_PASSWORD 1
#define PSA_WANT_KEY_TYPE_PASSWORD_HASH 1
#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_MD_C
#define MBEDTLS_HMAC_DRBG_C
#define MBEDTLS_PSA_BUILTIN_GET_ENTROPY
#endif
