// SPDX-License-Identifier: GPL-3.0-only
#include "skac_store.h"
#include <string.h>

#define MARKER_SIZE 20u
static const char *const banks[2] = {"bank0", "bank1"};
static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8u * i));
}
static uint32_t get32(const uint8_t *p)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= (uint32_t)p[i] << (8u * i);
    return value;
}
static skac_result_t marker_read(const skac_store_io_t *io, uint8_t *bank, uint64_t *gen)
{
    uint8_t data[MARKER_SIZE];
    size_t n = 0;
    skac_result_t r = io->read(io->context, "active", data, sizeof(data), &n);
    if (r != SKAC_OK) return r;
    if (n != sizeof(data) || memcmp(data, "SKCM", 4) || data[4] != 1 ||
        data[5] > 1 || data[6] || data[7] ||
        get32(data + 16) != skac_crc32(data, 16)) return SKAC_CORRUPT;
    *gen = 0;
    for (unsigned i = 0; i < 8; ++i) *gen |= (uint64_t)data[8 + i] << (8u * i);
    if (!*gen) return SKAC_CORRUPT;
    *bank = data[5];
    return SKAC_OK;
}
skac_result_t skac_store_load(const skac_store_io_t *io, skac_target_t target,
                               skac_config_t *out)
{
    if (!io || !io->read || !out) return SKAC_INVALID;
    uint8_t bank = 0;
    uint64_t generation = 0;
    skac_result_t r = marker_read(io, &bank, &generation);
    if (r != SKAC_OK) return r;
    uint8_t data[SKAC_CONFIG_WIRE_MAX];
    size_t n = 0;
    r = io->read(io->context, banks[bank], data, sizeof(data), &n);
    if (r == SKAC_NOT_FOUND) return SKAC_CORRUPT;
    if (r != SKAC_OK) return r;
    if (n > sizeof(data)) return SKAC_CORRUPT;
    skac_config_t c;
    r = skac_config_decode(data, n, target, &c);
    if (r != SKAC_OK) return r;
    if (c.generation != generation) return SKAC_CORRUPT;
    *out = c;
    return SKAC_OK;
}
skac_result_t skac_store_save(const skac_store_io_t *io, const skac_config_t *candidate,
                               uint64_t expected_generation)
{
    if (!io || !io->read || !io->write || !candidate) return SKAC_INVALID;
    skac_result_t r = skac_config_validate(candidate);
    if (r != SKAC_OK) return r;
    if (expected_generation == UINT64_MAX) return SKAC_CAPACITY;
    uint8_t active = 1;
    uint64_t generation = 0;
    r = marker_read(io, &active, &generation);
    if (r == SKAC_NOT_FOUND) {
        if (expected_generation) return SKAC_CONFLICT;
    } else {
        if (r != SKAC_OK) return r;
        // Refuse to write over a corrupt/incompatible authoritative state.
        skac_config_t current;
        r = skac_store_load(io, candidate->target, &current);
        if (r != SKAC_OK) return r;
        if (generation != expected_generation) return SKAC_CONFLICT;
    }
    skac_config_t next = *candidate;
    next.generation = expected_generation + 1;
    uint8_t wire[SKAC_CONFIG_WIRE_MAX];
    size_t n = 0;
    r = skac_config_encode(&next, wire, sizeof(wire), &n);
    if (r != SKAC_OK) return r;
    const uint8_t bank = (uint8_t)(1u - active);
    r = io->write(io->context, banks[bank], wire, n);
    if (r != SKAC_OK) return r;
    // Read back the complete staged bytes BEFORE changing the authority marker.
    uint8_t check[SKAC_CONFIG_WIRE_MAX];
    size_t check_n = 0;
    r = io->read(io->context, banks[bank], check, sizeof(check), &check_n);
    if (r != SKAC_OK) return r;
    if (check_n != n || memcmp(check, wire, n)) return SKAC_CORRUPT;
    uint8_t marker[MARKER_SIZE] = {'S', 'K', 'C', 'M', 1, bank, 0, 0};
    for (unsigned i = 0; i < 8; ++i) marker[8 + i] = (uint8_t)(next.generation >> (8u * i));
    put32(marker + 16, skac_crc32(marker, 16));
    return io->write(io->context, "active", marker, sizeof(marker));
}
