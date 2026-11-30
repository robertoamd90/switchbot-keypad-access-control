// SPDX-License-Identifier: GPL-3.0-only
#include "skac_nfc_bench.h"
#include "skac_touch.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t key[16] = {0x13u, 0x27u, 0x44u, 0x81u};
static const uint8_t nonce[12] = {0x10u, 0x20u, 0x30u, 0x40u};
static const uint8_t empty_plain = 0u;

static void make_reply(uint8_t status, const uint8_t *plain, size_t length,
    uint8_t frame[SKAC_NFC_BENCH_REPLY_MAX], size_t *frame_length)
{
    uint8_t cipher[16] = {0};
    uint8_t tag[2] = {0};
    assert(length <= sizeof(cipher));
    if (length) assert(skac_touch_seal(key, nonce, plain, length, cipher, tag) == SKAC_OK);
    else {
        // Empty AES-GCM has a valid tag. The existing helper accepts an empty
        // plaintext and still checks the native two-byte tag prefix.
        assert(skac_touch_seal(key, nonce, &empty_plain, 0u, cipher, tag) == SKAC_OK);
    }
    frame[0] = status;
    frame[1] = SKAC_NFC_BENCH_KEY_ID;
    frame[2] = tag[0];
    frame[3] = tag[1];
    if (length) memcpy(frame + 4u, cipher, length);
    *frame_length = length + 4u;
}

static void test_opening_and_handshake(void)
{
    static const uint8_t expected_opening[8] = {0x57u, 0u, 0u, 0u, 0x0fu, 0x21u, 0x03u, 0x88u};
    uint8_t opening[8] = {0};
    skac_nfc_bench_opening(opening);
    assert(memcmp(opening, expected_opening, sizeof(opening)) == 0);

    uint8_t reply[20] = {1u, 0u, 1u, 0u};
    memcpy(reply + 4u, nonce, sizeof(nonce));
    uint8_t parsed_nonce[12];
    assert(skac_nfc_bench_handshake(reply, sizeof(reply), parsed_nonce) == SKAC_NFC_BENCH_SESSION_READY);
    assert(memcmp(parsed_nonce, nonce, sizeof(nonce)) == 0);

    reply[0] = 2u;
    assert(skac_nfc_bench_handshake(reply, sizeof(reply), parsed_nonce) == SKAC_NFC_BENCH_DEVICE_REJECTED);
    assert(memcmp(parsed_nonce, (uint8_t[12]){0}, sizeof(parsed_nonce)) == 0);
    // Short error responses cannot establish a GCM session or release a nonce.
    for(size_t size=1;size<=4;size++) {
        memset(parsed_nonce,0xa5,sizeof(parsed_nonce));
        assert(skac_nfc_bench_handshake(reply,size,parsed_nonce)==SKAC_NFC_BENCH_INCONCLUSIVE);
        assert(memcmp(parsed_nonce,(uint8_t[12]){0},sizeof(parsed_nonce))==0);
    }
    reply[0] = 1u;
    reply[2] = 0u;
    assert(skac_nfc_bench_handshake(reply, sizeof(reply), parsed_nonce) == SKAC_NFC_BENCH_UNSUPPORTED);
    reply[2] = 1u;
    reply[19] = 1u;
    assert(skac_nfc_bench_handshake(reply, sizeof(reply), parsed_nonce) == SKAC_NFC_BENCH_SESSION_READY);
    reply[19] = 0u;
    assert(skac_nfc_bench_handshake(reply, sizeof(reply) - 1u, parsed_nonce) == SKAC_NFC_BENCH_INCONCLUSIVE);
}

static void test_request_bounds(void)
{
    static const uint8_t slot99[] = {0x0fu, 0x53u, 0x03u, 0x01u, 99u};
    uint8_t body[5];
    assert(skac_nfc_bench_request(99u, body) == SKAC_OK);
    assert(memcmp(body, slot99, sizeof(body)) == 0);
    memset(body, 0xa5, sizeof(body));
    assert(skac_nfc_bench_request(100u, body) == SKAC_INVALID);
    assert(memcmp(body, (uint8_t[5]){0}, sizeof(body)) == 0);
}

static void test_response_verification(void)
{
    uint8_t frame[SKAC_NFC_BENCH_REPLY_MAX] = {0};
    size_t frame_length = 0u;
    uint8_t status = 0u;
    skac_nfc_bench_occupancy_t occupancy = SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN;
    const uint8_t opaque[3] = {0x31u, 0x72u, 0x19u};
    make_reply(1u, opaque, sizeof(opaque), frame, &frame_length);
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length, &status, &occupancy) == SKAC_NFC_BENCH_VERIFIED);
    assert(status == 1u && occupancy == SKAC_NFC_BENCH_OCCUPIED);

    frame[2] ^= 1u;
    occupancy = SKAC_NFC_BENCH_OCCUPIED;
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length, &status, &occupancy) == SKAC_NFC_BENCH_BAD_TAG);
    assert(occupancy == SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN);
    frame[2] ^= 1u;
    frame[1] = 0x87u;
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length, &status, &occupancy) == SKAC_NFC_BENCH_WRONG_KEY);
    frame[1] = SKAC_NFC_BENCH_KEY_ID;

    // Bare status 2 is the reference's absence signal, retained only as a
    // candidate because the clear status byte has no GCM coverage.
    make_reply(2u, &empty_plain, 0u, frame, &frame_length);
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length,
        &status, &occupancy) == SKAC_NFC_BENCH_EMPTY_CANDIDATE);
    assert(status == 2u && occupancy == SKAC_NFC_BENCH_EMPTY);
    frame[2] ^= 1u;
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length,
        &status, &occupancy) == SKAC_NFC_BENCH_BAD_TAG);

    make_reply(2u, opaque, sizeof(opaque), frame, &frame_length);
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length, &status, &occupancy) == SKAC_NFC_BENCH_INCONCLUSIVE);
    assert(occupancy == SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN);

    make_reply(3u, &empty_plain, 0u, frame, &frame_length);
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length, &status, &occupancy) == SKAC_NFC_BENCH_DEVICE_REJECTED);
    make_reply(6u, opaque, sizeof(opaque), frame, &frame_length);
    assert(skac_nfc_bench_response(key, nonce, frame, frame_length, &status, &occupancy) == SKAC_NFC_BENCH_VERIFIED);
    assert(status == 6u && occupancy == SKAC_NFC_BENCH_OCCUPIED);

    frame[1] = SKAC_NFC_BENCH_KEY_ID;
    assert(skac_nfc_bench_response(key, nonce, frame, SKAC_NFC_BENCH_REPLY_MAX + 1u,
        &status, &occupancy) == SKAC_NFC_BENCH_MALFORMED);
    assert(skac_nfc_bench_response(key, nonce, frame, 3u, &status, &occupancy) == SKAC_NFC_BENCH_MALFORMED);
    assert(skac_nfc_bench_response(key, nonce, NULL, 0u, &status, &occupancy) == SKAC_NFC_BENCH_MALFORMED);
}

static void test_empty_gcm_tag(void)
{
    const uint8_t zero_key[16] = {0};
    const uint8_t zero_nonce[12] = {0};
    // NIST AES-GCM empty-message tag starts with 58e2; only this native
    // 16-bit prefix is checked by the existing interoperability contract.
    const uint8_t frame[4] = {1u, SKAC_NFC_BENCH_KEY_ID, 0x58u, 0xe2u};
    uint8_t status = 0u;
    skac_nfc_bench_occupancy_t occupancy = SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN;
    assert(skac_nfc_bench_response(zero_key, zero_nonce, frame, sizeof(frame),
        &status, &occupancy) == SKAC_NFC_BENCH_VERIFIED);
    assert(status == 1u && occupancy == SKAC_NFC_BENCH_OCCUPIED);
    uint8_t changed[4];
    memcpy(changed, frame, sizeof(changed));
    changed[3] ^= 1u;
    assert(skac_nfc_bench_response(zero_key, zero_nonce, changed, sizeof(changed),
        &status, &occupancy) == SKAC_NFC_BENCH_BAD_TAG);
}

int main(void)
{
    assert(skac_crypto_init() == SKAC_OK);
    test_opening_and_handshake();
    test_request_bounds();
    test_response_verification();
    test_empty_gcm_tag();
    puts("PASS NFC bench codec: GCM verification, bounded occupancy parsing, and ambiguous status handling");
    return 0;
}
