// SPDX-License-Identifier: GPL-3.0-only
#include "skac_nfc_bench.h"

#include "skac_touch.h"

#include <string.h>

void skac_nfc_bench_opening(uint8_t out[8])
{
    static const uint8_t opening[8] = {0x57u, 0u, 0u, 0u, 0x0fu, 0x21u, 0x03u, SKAC_NFC_BENCH_KEY_ID};
    if (out) memcpy(out, opening, sizeof(opening));
}

skac_nfc_bench_result_t skac_nfc_bench_handshake(const uint8_t *reply,
    size_t reply_length, uint8_t nonce[SKAC_NFC_BENCH_NONCE_SIZE])
{
    if (!nonce) return SKAC_NFC_BENCH_MALFORMED;
    memset(nonce, 0, SKAC_NFC_BENCH_NONCE_SIZE);
    if (!reply || reply_length != 20u) return SKAC_NFC_BENCH_INCONCLUSIVE;
    if (reply[0] != 1u) return SKAC_NFC_BENCH_DEVICE_REJECTED;
    if (reply[2] != 1u) return SKAC_NFC_BENCH_UNSUPPORTED;
    // The reference only interprets status/mode and the 12-byte nonce here.
    // Header bytes 1/3 and the four trailing bytes are opaque, unverified data.
    memcpy(nonce, reply + 4u, SKAC_NFC_BENCH_NONCE_SIZE);
    return SKAC_NFC_BENCH_SESSION_READY;
}

skac_result_t skac_nfc_bench_request(uint8_t slot, uint8_t body[5])
{
    return skac_keypad_nfc_exists_body(slot, body);
}

static skac_nfc_bench_result_t open_payload(const uint8_t key[16],
    const uint8_t nonce[SKAC_NFC_BENCH_NONCE_SIZE], const uint8_t *frame,
    size_t frame_length, uint8_t *status, uint8_t plain[16])
{
    if (status) *status = 0u;
    if (plain) memset(plain, 0, 16u);
    if (!key || !nonce || !frame || !status || !plain ||
        frame_length < 4u || frame_length > SKAC_NFC_BENCH_REPLY_MAX)
        return SKAC_NFC_BENCH_MALFORMED;
    if (frame[1] != SKAC_NFC_BENCH_KEY_ID) return SKAC_NFC_BENCH_WRONG_KEY;
    *status = frame[0];
    const size_t cipher_length = frame_length - 4u;
    if (skac_touch_open(key, nonce, frame + 4u, cipher_length, frame + 2u, plain) != SKAC_OK) {
        skac_crypto_zero(plain, 16u);
        return SKAC_NFC_BENCH_BAD_TAG;
    }
    return SKAC_NFC_BENCH_VERIFIED;
}

skac_nfc_bench_result_t skac_nfc_bench_response(
    const uint8_t key[16], const uint8_t nonce[SKAC_NFC_BENCH_NONCE_SIZE],
    const uint8_t *frame, size_t frame_length, uint8_t *out_status,
    skac_nfc_bench_occupancy_t *out_occupancy)
{
    if (out_status) *out_status = 0u;
    if (out_occupancy) *out_occupancy = SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN;
    if (!key || !nonce || !out_status || !out_occupancy || !frame || frame_length < 4u ||
        frame_length > SKAC_NFC_BENCH_REPLY_MAX)
        return SKAC_NFC_BENCH_MALFORMED;
    if (frame[1] != SKAC_NFC_BENCH_KEY_ID) return SKAC_NFC_BENCH_WRONG_KEY;
    *out_status = frame[0];

    // Verify even status-only replies: the GCM tag authenticates the empty
    // payload. The clear status itself is outside GCM AAD, so status 2 remains
    // only a candidate absence signal after verification.
    uint8_t plain[16] = {0};
    const skac_nfc_bench_result_t verified = open_payload(key, nonce, frame,
        frame_length, out_status, plain);
    skac_crypto_zero(plain, sizeof(plain));
    if (verified != SKAC_NFC_BENCH_VERIFIED) return verified;
    if (frame[0] != 1u && frame[0] != 6u) {
        // The GCM payload is verified, while the clear response status is not.
        if (frame[0] == 2u) {
            if (frame_length != 4u) return SKAC_NFC_BENCH_INCONCLUSIVE;
            *out_occupancy = SKAC_NFC_BENCH_EMPTY;
            return SKAC_NFC_BENCH_EMPTY_CANDIDATE;
        }
        return SKAC_NFC_BENCH_DEVICE_REJECTED;
    }
    *out_occupancy = SKAC_NFC_BENCH_OCCUPIED;
    return SKAC_NFC_BENCH_VERIFIED;
}
