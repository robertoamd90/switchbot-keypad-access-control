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
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    assert(skac_crypto_init()==SKAC_OK);
    assert(skac_crypto_selftest()==SKAC_OK);
    // Independently written test using public RFC7914 section 11 prefix bytes.
    // This cost is a standard primitive vector, NOT an admin credential policy.
    const uint8_t expected[32]={
        0x4d,0xdc,0xd8,0xf6,0x0b,0x98,0xbe,0x21,0x83,0x0c,0xee,0x5e,0xf2,0x27,0x01,0xf9,
        0x64,0x1a,0x44,0x18,0xd0,0x4c,0x04,0x14,0xae,0xff,0x08,0x87,0x6b,0x34,0xab,0x56};
    uint8_t out[32];
    assert(skac_crypto_pbkdf2_sha256((const uint8_t *)"Password",8,
        (const uint8_t *)"NaCl",4,80000,out)==SKAC_OK);
    assert(skac_crypto_equal32(out,expected));
    out[31]^=1;
    assert(!skac_crypto_equal32(out,expected));
    assert(!skac_crypto_equal32(NULL,expected));
    assert(skac_crypto_pbkdf2_sha256(NULL,1,NULL,0,1,out)==SKAC_INVALID);
    const uint8_t zero[32]={0};
    assert(memcmp(out,zero,32)==0);
    memset(out,0x55,sizeof(out));
    assert(skac_crypto_pbkdf2_sha256((const uint8_t *)"x",1,
        (const uint8_t *)"y",1,0,out)==SKAC_INVALID && memcmp(out,zero,32)==0);
    assert(skac_crypto_pbkdf2_sha256((const uint8_t *)"x",129,
        (const uint8_t *)"y",1,1,out)==SKAC_INVALID);
    assert(skac_crypto_pbkdf2_sha256((const uint8_t *)"x",1,
        (const uint8_t *)"y",65,1,out)==SKAC_INVALID);
    assert(skac_crypto_pbkdf2_sha256((const uint8_t *)"x",1,
        (const uint8_t *)"y",1,1200001,out)==SKAC_INVALID);
    assert(skac_crypto_sha256(NULL,1,out)==SKAC_INVALID && memcmp(out,zero,32)==0);
    assert(skac_crypto_sha256((const uint8_t *)"x",4097,out)==SKAC_INVALID);
    assert(skac_crypto_sha256(NULL,0,out)==SKAC_OK);
    skac_crypto_zero(out,sizeof(out));
    assert(memcmp(out,zero,32)==0);
    puts("PASS crypto: real pinned PSA backend, RFC7914 vectors, hash self-check, bounds and cleanup");
    return 0;
}
