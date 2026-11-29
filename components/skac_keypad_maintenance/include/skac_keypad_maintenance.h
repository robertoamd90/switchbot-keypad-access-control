// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_KEYPAD_MAINTENANCE_H
#define SKAC_KEYPAD_MAINTENANCE_H

#include "skac_config.h"

#define SKAC_KEYPAD_MAINTENANCE_SLOT_COUNT 100u
#define SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA 11u
#define SKAC_KEYPAD_MAINTENANCE_MAX_CHUNKS 15u
#define SKAC_KEYPAD_MAINTENANCE_BODY_SIZE 16u
#define SKAC_KEYPAD_MAINTENANCE_MAX_DIGITS 162u
#define SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE 17u

typedef struct {
    uint8_t slot;
    uint8_t type;
    bool present;
} skac_keypad_pin_metadata_t;

// Logical plaintext bodies start at 0x0f. The transport adapter supplies the
// outer 0x57/key-ID/nonce envelope and must verify reply authentication before
// passing a reply to a parser. Only one outstanding request per peer is allowed;
// this codec makes no session epoch or replay assumptions.
//
// Inventory is limited in software to slots 0..99; this is not a verified claim
// about every firmware's physical capacity. NFC inventory checks occupancy only
// and intentionally does not fetch opaque card bytes.
skac_result_t skac_keypad_pin_read_body(uint8_t slot, uint8_t out[6]);
skac_result_t skac_keypad_nfc_exists_body(uint8_t slot, uint8_t out[5]);
skac_result_t skac_keypad_pin_delete_body(uint8_t slot, uint8_t out[5]);

// Build exactly one indexed chunk. ASCII PIN input is converted directly to
// 0..9 digit values; no whole-PIN copy is retained. requested_slot is 0..99 or
// 0xff for automatic allocation. Callers send only *out_length bytes per chunk;
// the final chunk is commonly shorter than 16 bytes. All outputs are cleared on
// error. The full input is revalidated on every call before any chunk is emitted.
skac_result_t skac_keypad_pin_add_chunk(const uint8_t *ascii_digits,
    size_t digit_count, uint8_t requested_slot, size_t chunk_index,
    uint8_t out[SKAC_KEYPAD_MAINTENANCE_BODY_SIZE], size_t *out_length,
    uint8_t *out_total_chunks);

// Parses only nonsecret PIN metadata. The entire fixed reply buffer is wiped on
// every return. On failure, *out is zeroed. PIN digits and timestamps are never
// returned or interpreted. reply may contain up to 17 bytes including status.
skac_result_t skac_keypad_pin_metadata_parse(
    uint8_t reply[SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE], size_t reply_length,
    uint8_t requested_slot, skac_keypad_pin_metadata_t *out);

// Status-only NFC occupancy parser: status 2 is absent, statuses 1 and 6 present.
// Reply length is bounded to the fixed 17-byte transport reply. No NFC/card
// payload is accepted or returned by this inventory API.
skac_result_t skac_keypad_nfc_exists_parse(const uint8_t *reply,
    size_t reply_length, bool *out_exists);

#endif
