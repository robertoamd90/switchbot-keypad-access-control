// SPDX-License-Identifier: GPL-3.0-only
#include "skac_owner_store.h"
#include <string.h>

static void put(uint8_t *p, uint64_t value, size_t n)
{
    for (size_t i = 0; i < n; ++i) p[i] = (uint8_t)(value >> (8u * i));
}
static uint64_t get(const uint8_t *p, size_t n)
{
    uint64_t value = 0;
    for (size_t i = 0; i < n; ++i) value |= (uint64_t)p[i] << (8u * i);
    return value;
}
static bool valid_io(const skac_owner_io_t *io)
{
    return io && io->protection && io->read && io->write;
}
static skac_result_t decode(const uint8_t *wire, size_t n, skac_owner_snapshot_t *out)
{
    if (n != SKAC_OWNER_WIRE_SIZE || memcmp(wire, "SKOW", 4) || wire[4] != 1 ||
        wire[5] || wire[6] || wire[7] || !get(wire + 8, 8) ||
        skac_crc32(wire, 88) != get(wire + 88, 4)) return SKAC_CORRUPT;
    skac_owner_snapshot_t value = {0};
    value.generation = get(wire + 8, 8);
    value.record.version = (uint32_t)get(wire + 16, 4);
    value.record.iterations = (uint32_t)get(wire + 20, 4);
    memcpy(value.record.salt, wire + 24, 32);
    memcpy(value.record.verifier, wire + 56, 32);
    const skac_result_t status = skac_auth_record_valid(&value.record) ? SKAC_OK : SKAC_CORRUPT;
    if (status == SKAC_OK) *out = value;
    skac_crypto_zero(&value, sizeof(value));
    return status;
}
skac_result_t skac_owner_load(const skac_owner_io_t *io, skac_owner_snapshot_t *out)
{
    if (!valid_io(io) || !out) return SKAC_INVALID;
    skac_result_t status = io->protection(io->context);
    if (status != SKAC_OK) return status;
    uint8_t wire[SKAC_OWNER_WIRE_SIZE] = {0};
    size_t n = 0;
    status = io->read(io->context, wire, sizeof(wire), &n);
    if (status == SKAC_OK) status = decode(wire, n, out);
    skac_crypto_zero(wire, sizeof(wire));
    return status;
}
skac_result_t skac_owner_save(const skac_owner_io_t *io,
    const skac_auth_record_t *record, uint64_t expected)
{
    if (!valid_io(io) || !skac_auth_record_valid(record) || expected == UINT64_MAX)
        return SKAC_INVALID;
    skac_owner_snapshot_t current = {0};
    skac_result_t status = skac_owner_load(io, &current);
    if (status == SKAC_NOT_FOUND) status = expected == 0 ? SKAC_OK : SKAC_CONFLICT;
    else if (status == SKAC_OK && current.generation != expected) status = SKAC_CONFLICT;
    skac_crypto_zero(&current, sizeof(current));
    if (status != SKAC_OK) return status;
    uint8_t wire[SKAC_OWNER_WIRE_SIZE] = {0}, check[SKAC_OWNER_WIRE_SIZE] = {0};
    memcpy(wire, "SKOW", 4);
    wire[4] = 1;
    put(wire + 8, expected + 1, 8);
    put(wire + 16, record->version, 4);
    put(wire + 20, record->iterations, 4);
    memcpy(wire + 24, record->salt, 32);
    memcpy(wire + 56, record->verifier, 32);
    put(wire + 88, skac_crc32(wire, 88), 4);
    status = io->protection(io->context);
    if (status == SKAC_OK) status = io->write(io->context, wire, sizeof(wire));
    size_t n = 0;
    if (status == SKAC_OK) status = io->protection(io->context);
    if (status == SKAC_OK) status = io->read(io->context, check, sizeof(check), &n);
    if (status == SKAC_OK && (n != sizeof(check) || !skac_crypto_equal(wire, check, n)))
        status = SKAC_CORRUPT;
    skac_crypto_zero(wire, sizeof(wire));
    skac_crypto_zero(check, sizeof(check));
    return status;
}
