// SPDX-License-Identifier: GPL-3.0-only
#include "skac_keypad_maintenance.h"

#include "skac_crypto.h"

#include <string.h>

static bool slot_valid(uint8_t slot)
{
    return slot < SKAC_KEYPAD_MAINTENANCE_SLOT_COUNT;
}

skac_result_t skac_keypad_pin_read_body(uint8_t slot, uint8_t out[6])
{
    if (out == NULL) return SKAC_INVALID;
    skac_crypto_zero(out, 6u);
    if (!slot_valid(slot)) return SKAC_INVALID;
    const uint8_t body[6] = {0x0fu, 0x53u, 0x02u, 0x01u, slot, 0x00u};
    memcpy(out, body, sizeof(body));
    return SKAC_OK;
}

skac_result_t skac_keypad_nfc_exists_body(uint8_t slot, uint8_t out[5])
{
    if (out == NULL) return SKAC_INVALID;
    skac_crypto_zero(out, 5u);
    if (!slot_valid(slot)) return SKAC_INVALID;
    const uint8_t body[5] = {0x0fu, 0x53u, 0x03u, 0x01u, slot};
    memcpy(out, body, sizeof(body));
    return SKAC_OK;
}

skac_result_t skac_keypad_pin_delete_body(uint8_t slot, uint8_t out[5])
{
    if (out == NULL) return SKAC_INVALID;
    skac_crypto_zero(out, 5u);
    if (!slot_valid(slot)) return SKAC_INVALID;
    const uint8_t body[5] = {0x0fu, 0x52u, 0x02u, 0x05u, slot};
    memcpy(out, body, sizeof(body));
    return SKAC_OK;
}

static uint8_t pin_stream_byte(const uint8_t *digits, size_t digit_count,
                               uint8_t slot, size_t offset)
{
    if (offset == 0u) return slot;
    if (offset == 1u) return 0u; // permanent type
    if (offset == 2u) return (uint8_t)digit_count;
    return (uint8_t)(digits[offset - 3u] - (uint8_t)'0');
}

skac_result_t skac_keypad_pin_add_chunk(const uint8_t *ascii_digits,
    size_t digit_count, uint8_t requested_slot, size_t chunk_index,
    uint8_t out[SKAC_KEYPAD_MAINTENANCE_BODY_SIZE], size_t *out_length,
    uint8_t *out_total_chunks)
{
    if (out_length != NULL) *out_length = 0u;
    if (out_total_chunks != NULL) *out_total_chunks = 0u;
    if (out != NULL) skac_crypto_zero(out, SKAC_KEYPAD_MAINTENANCE_BODY_SIZE);
    if (out == NULL || out_length == NULL || out_total_chunks == NULL ||
        ascii_digits == NULL || digit_count == 0u ||
        digit_count > SKAC_KEYPAD_MAINTENANCE_MAX_DIGITS ||
        !(slot_valid(requested_slot) || requested_slot == 0xffu)) {
        return SKAC_INVALID;
    }
    for (size_t i = 0u; i < digit_count; ++i) {
        if (ascii_digits[i] < (uint8_t)'0' || ascii_digits[i] > (uint8_t)'9') {
            return SKAC_INVALID;
        }
    }

    const size_t stream_length = digit_count + 3u;
    const size_t chunk_count = (stream_length + SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA - 1u) /
                               SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA;
    if (chunk_count == 0u || chunk_count > SKAC_KEYPAD_MAINTENANCE_MAX_CHUNKS) {
        return SKAC_INVALID;
    }
    if (chunk_index >= chunk_count || chunk_index >= SKAC_KEYPAD_MAINTENANCE_MAX_CHUNKS) {
        return SKAC_INVALID;
    }
    out[0] = 0x0fu;
    out[1] = 0x52u;
    out[2] = 0x02u;
    out[3] = 0x02u;
    out[4] = (uint8_t)((chunk_count << 4u) | chunk_index);
    const size_t stream_offset = chunk_index * SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA;
    size_t remaining = stream_length - stream_offset;
    if (remaining > SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA) {
        remaining = SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA;
    }
    for (size_t j = 0u; j < remaining; ++j) {
        out[5u + j] = pin_stream_byte(ascii_digits, digit_count, requested_slot,
                                      stream_offset + j);
    }
    *out_length = 5u + remaining;
    *out_total_chunks = (uint8_t)chunk_count;
    return SKAC_OK;
}

static void pin_reply_cleanup(uint8_t *reply, skac_keypad_pin_metadata_t *out)
{
    if (out != NULL) skac_crypto_zero(out, sizeof(*out));
    if (reply != NULL) skac_crypto_zero(reply, SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE);
}

skac_result_t skac_keypad_pin_metadata_parse(
    uint8_t reply[SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE], size_t reply_length,
    uint8_t requested_slot, skac_keypad_pin_metadata_t *out)
{
    if (reply == NULL || out == NULL) {
        pin_reply_cleanup(reply, out);
        return SKAC_INVALID;
    }
    skac_crypto_zero(out, sizeof(*out));
    skac_result_t result = SKAC_CORRUPT;
    if (reply_length < 4u || reply_length > SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE ||
        !slot_valid(requested_slot) || (reply[0] != 1u && reply[0] != 6u)) {
        goto cleanup;
    }
    const uint8_t type = reply[2];
    const uint8_t count = reply[3];
    if (type > 5u || (size_t)count > reply_length - 4u) goto cleanup;
    for (size_t i = 0u; i < (size_t)count; ++i) {
        if (reply[4u + i] > 9u) goto cleanup;
    }
    out->slot = requested_slot;
    out->type = type;
    out->present = count != 0u;
    result = SKAC_OK;

cleanup:
    skac_crypto_zero(reply, SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE);
    if (result != SKAC_OK) skac_crypto_zero(out, sizeof(*out));
    return result;
}

skac_result_t skac_keypad_nfc_exists_parse(const uint8_t *reply,
    size_t reply_length, bool *out_exists)
{
    if (out_exists == NULL) return SKAC_INVALID;
    *out_exists = false;
    if (reply == NULL || reply_length < 1u ||
        reply_length > SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE) return SKAC_INVALID;
    if (reply[0] == 2u) return SKAC_OK;
    if (reply[0] == 1u || reply[0] == 6u) {
        *out_exists = true;
        return SKAC_OK;
    }
    return SKAC_CORRUPT;
}
