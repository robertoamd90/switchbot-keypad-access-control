// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_NFC_BENCH_H
#define SKAC_NFC_BENCH_H

#include "skac_keypad_maintenance.h"

#define SKAC_NFC_BENCH_KEY_ID 0x88u
#define SKAC_NFC_BENCH_REPLY_MAX 20u
#define SKAC_NFC_BENCH_NONCE_SIZE 12u

typedef enum {
    SKAC_NFC_BENCH_VERIFIED,
    SKAC_NFC_BENCH_SESSION_READY,
    SKAC_NFC_BENCH_EMPTY_CANDIDATE,
    SKAC_NFC_BENCH_DEVICE_REJECTED,
    SKAC_NFC_BENCH_UNSUPPORTED,
    SKAC_NFC_BENCH_BAD_TAG,
    SKAC_NFC_BENCH_WRONG_KEY,
    SKAC_NFC_BENCH_MALFORMED,
    SKAC_NFC_BENCH_INCONCLUSIVE
} skac_nfc_bench_result_t;

typedef enum {
    SKAC_NFC_BENCH_OCCUPIED,
    SKAC_NFC_BENCH_EMPTY,
    SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN
} skac_nfc_bench_occupancy_t;

// Build the existing native GCM session-opening request for key slot 0x88.
void skac_nfc_bench_opening(uint8_t out[8]);

// Check fixed-size GCM-session reply framing and return its nonce. This does not
// claim cryptographic authentication of the handshake. Unexpected framing is
// INCONCLUSIVE and never causes a mode fallback.
// The caller must wipe nonce after the link closes.
skac_nfc_bench_result_t skac_nfc_bench_handshake(const uint8_t *reply,
    size_t reply_length, uint8_t nonce[SKAC_NFC_BENCH_NONCE_SIZE]);

// Build one read-only occupancy query for documented slots 0..99.
skac_result_t skac_nfc_bench_request(uint8_t slot, uint8_t body[5]);

// Verify response tag using the existing native GCM verifier before inspecting
// occupancy. No plaintext or NFC/card data is returned. The clear outer status
// is reported separately because the protocol's empty-AAD tag does not cover it.
// Status 2 is an empty candidate only after its GCM body/tag verifies; the
// clear status itself is not covered by the protocol's empty AAD.
skac_nfc_bench_result_t skac_nfc_bench_response(
    const uint8_t key[16], const uint8_t nonce[SKAC_NFC_BENCH_NONCE_SIZE],
    const uint8_t *frame, size_t frame_length, uint8_t *out_status,
    skac_nfc_bench_occupancy_t *out_occupancy);

#endif
