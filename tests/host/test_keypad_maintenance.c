// SPDX-License-Identifier: GPL-3.0-only
#include "skac_keypad_maintenance.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool all_zero(const uint8_t *data, size_t length)
{
    for (size_t i = 0u; i < length; ++i) {
        if (data[i] != 0u) return false;
    }
    return true;
}

static void test_request_bodies(void)
{
    static const uint8_t pin_read[] = {0x0f, 0x53, 0x02, 0x01, 0x63, 0x00};
    static const uint8_t nfc_exists[] = {0x0f, 0x53, 0x03, 0x01, 0x00};
    static const uint8_t pin_delete[] = {0x0f, 0x52, 0x02, 0x05, 0x63};
    uint8_t body6[6];
    uint8_t body5[5];
    memset(body6, 0xaa, sizeof(body6));
    assert(skac_keypad_pin_read_body(99u, body6) == SKAC_OK);
    assert(memcmp(body6, pin_read, sizeof(pin_read)) == 0);
    assert(skac_keypad_nfc_exists_body(0u, body5) == SKAC_OK);
    assert(memcmp(body5, nfc_exists, sizeof(nfc_exists)) == 0);
    assert(skac_keypad_pin_delete_body(99u, body5) == SKAC_OK);
    assert(memcmp(body5, pin_delete, sizeof(pin_delete)) == 0);
    memset(body6, 0xaa, sizeof(body6));
    assert(skac_keypad_pin_read_body(100u, body6) == SKAC_INVALID);
    assert(all_zero(body6, sizeof(body6)));
}

static void check_add_roundtrip(const uint8_t *digits, size_t length, uint8_t slot)
{
    const size_t expected_count = (length + 3u + 10u) / 11u;
    uint8_t stream[SKAC_KEYPAD_MAINTENANCE_MAX_DIGITS + 3u];
    size_t written = 0u;
    for (size_t i = 0u; i < expected_count; ++i) {
        uint8_t body[SKAC_KEYPAD_MAINTENANCE_BODY_SIZE];
        size_t body_length = 0u;
        uint8_t total_chunks = 0u;
        assert(skac_keypad_pin_add_chunk(digits, length, slot, i, body,
            &body_length, &total_chunks) == SKAC_OK);
        assert(total_chunks == expected_count);
        assert(body[0] == 0x0fu && body[1] == 0x52u && body[2] == 0x02u && body[3] == 0x02u);
        assert(body[4] == (uint8_t)((expected_count << 4u) | i));
        assert(body_length >= 6u && body_length <= SKAC_KEYPAD_MAINTENANCE_BODY_SIZE);
        const size_t chunk_payload = body_length - 5u;
        assert(chunk_payload <= SKAC_KEYPAD_MAINTENANCE_CHUNK_DATA);
        assert(all_zero(body + body_length, sizeof(body) - body_length));
        memcpy(stream + written, body + 5u, chunk_payload);
        written += chunk_payload;
    }
    assert(written == length + 3u);
    assert(stream[0] == slot && stream[1] == 0u && stream[2] == length);
    for (size_t i = 0u; i < length; ++i) {
        assert(stream[3u + i] == (uint8_t)(digits[i] - (uint8_t)'0'));
    }
}

static void test_add_framing(void)
{
    uint8_t body[SKAC_KEYPAD_MAINTENANCE_BODY_SIZE];
    size_t body_length = 99u;
    uint8_t total_chunks = 99u;
    static const uint8_t pin1[] = {'7'};
    assert(skac_keypad_pin_add_chunk(pin1, sizeof(pin1), 0xffu, 0u, body,
        &body_length, &total_chunks) == SKAC_OK);
    static const uint8_t one_body[] = {0x0f, 0x52, 0x02, 0x02, 0x10, 0xff, 0x00, 0x01, 0x07};
    assert(total_chunks == 1u && body_length == sizeof(one_body));
    assert(memcmp(body, one_body, sizeof(one_body)) == 0);
    assert(all_zero(body + body_length, sizeof(body) - body_length));

    uint8_t digits[SKAC_KEYPAD_MAINTENANCE_MAX_DIGITS];
    memset(digits, '4', sizeof(digits));
    check_add_roundtrip(digits, 8u, 0u);    // one frame exactly fills 11-byte data area
    check_add_roundtrip(digits, 9u, 99u);   // stream crosses chunk boundary
    check_add_roundtrip(digits, 162u, 0xffu); // maximum 15 chunks

    memset(body, 0xaa, sizeof(body));
    body_length = 5u;
    total_chunks = 5u;
    assert(skac_keypad_pin_add_chunk(digits, 163u, 0u, 0u, body,
        &body_length, &total_chunks) == SKAC_INVALID);
    assert(body_length == 0u && total_chunks == 0u && all_zero(body, sizeof(body)));
    static const uint8_t not_ascii_digits[] = {'1', 0x00, '3'};
    assert(skac_keypad_pin_add_chunk(not_ascii_digits, sizeof(not_ascii_digits), 0u, 0u,
        body, &body_length, &total_chunks) == SKAC_INVALID);
    assert(body_length == 0u && total_chunks == 0u && all_zero(body, sizeof(body)));
    assert(skac_keypad_pin_add_chunk(pin1, sizeof(pin1), 100u, 0u, body,
        &body_length, &total_chunks) == SKAC_INVALID);
    assert(body_length == 0u && total_chunks == 0u && all_zero(body, sizeof(body)));
    assert(skac_keypad_pin_add_chunk(pin1, sizeof(pin1), 0u, 1u, body,
        &body_length, &total_chunks) == SKAC_INVALID);
    assert(body_length == 0u && total_chunks == 0u && all_zero(body, sizeof(body)));
}

static void test_pin_metadata_parser(void)
{
    skac_keypad_pin_metadata_t metadata;
    uint8_t reply[SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE];
    memset(reply, 0, sizeof(reply));
    reply[0] = 1u;
    reply[1] = 0xa5u; // ignored by the source parser; not treated as an opcode guarantee
    reply[2] = 0u;
    reply[3] = 3u;
    reply[4] = 1u;
    reply[5] = 2u;
    reply[6] = 3u;
    memset(&metadata, 0xa5, sizeof(metadata));
    assert(skac_keypad_pin_metadata_parse(reply, sizeof(reply), 12u, &metadata) == SKAC_OK);
    assert(metadata.slot == 12u && metadata.type == 0u && metadata.present);
    assert(all_zero(reply, sizeof(reply)));

    memset(reply, 0, sizeof(reply));
    reply[0] = 6u;
    reply[2] = 1u;
    reply[3] = 0u;
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 12u, &metadata) == SKAC_OK);
    assert(metadata.slot == 12u && metadata.type == 1u && !metadata.present);
    assert(all_zero(reply, sizeof(reply)));

    memset(reply, 0, sizeof(reply));
    reply[0] = 2u;
    memset(&metadata, 0xa5, sizeof(metadata));
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 12u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    reply[2] = 6u;
    reply[3] = 0u;
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 12u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    reply[2] = 0u;
    reply[3] = 2u;
    reply[4] = 1u;
    reply[5] = 0x0au;
    assert(skac_keypad_pin_metadata_parse(reply, 6u, 12u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    reply[3] = 5u;
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 12u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    reply[3] = 0u;
    assert(skac_keypad_pin_metadata_parse(reply, 18u, 12u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 100u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    reply[3] = 1u;
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 12u, &metadata) == SKAC_CORRUPT);
    assert(all_zero(reply, sizeof(reply)) && all_zero((const uint8_t *)&metadata, sizeof(metadata)));
    reply[0] = 1u;
    memset(&metadata, 0xa5, sizeof(metadata));
    assert(skac_keypad_pin_metadata_parse(reply, 4u, 12u, NULL) == SKAC_INVALID);
    assert(all_zero(reply, sizeof(reply)));
    assert(skac_keypad_pin_metadata_parse(NULL, 0u, 12u, &metadata) == SKAC_INVALID);
    assert(all_zero((const uint8_t *)&metadata, sizeof(metadata)));
}

static void test_nfc_status_parser(void)
{
    bool exists = true;
    const uint8_t absent[] = {2u};
    const uint8_t present_ok[] = {1u};
    const uint8_t present_btl[] = {6u};
    const uint8_t invalid[] = {3u};
    const uint8_t oversized[SKAC_KEYPAD_MAINTENANCE_REPLY_SIZE + 1u] = {1u};
    assert(skac_keypad_nfc_exists_parse(absent, sizeof(absent), &exists) == SKAC_OK && !exists);
    assert(skac_keypad_nfc_exists_parse(present_ok, sizeof(present_ok), &exists) == SKAC_OK && exists);
    assert(skac_keypad_nfc_exists_parse(present_btl, sizeof(present_btl), &exists) == SKAC_OK && exists);
    exists = true;
    assert(skac_keypad_nfc_exists_parse(invalid, sizeof(invalid), &exists) == SKAC_CORRUPT && !exists);
    exists = true;
    assert(skac_keypad_nfc_exists_parse(oversized, sizeof(oversized), &exists) == SKAC_INVALID && !exists);
    assert(skac_keypad_nfc_exists_parse(NULL, 0u, &exists) == SKAC_INVALID && !exists);
}

int main(void)
{
    test_request_bodies();
    test_add_framing();
    test_pin_metadata_parser();
    test_nfc_status_parser();
    puts("PASS keypad maintenance codec: bounded bodies, metadata-only parsing, and secret-buffer wiping");
    return 0;
}
