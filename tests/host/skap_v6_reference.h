// SPDX-License-Identifier: GPL-3.0-only
// Reference SKAP v6 builder (proposal, docs/PHASE_B_B2B_PREPARATION.md).
// Test-only spec-as-code. It builds v6 bytes from a valid v5 image without the
// firmware codec, so a later B2b encoder and decoder can be checked against an
// independent definition. Changing these bytes changes the proposed format.
//
// v6 = v5 layout, then the Phase B extension, then the CRC:
//   u8 schedule_count (0..4)
//   per schedule: u8 id (1..4, ascending), u8 name length (1..47) + bytes,
//                 u8 window_count (1..4),
//                 per window: u8 days (bit 0 Monday .. bit 6 Sunday, nonzero,
//                             bit 7 zero), u16 start minute, u16 end minute
//                             (both < 1440, end != start, end < start crosses
//                             midnight and belongs to the start day)
//   per rule, in rule-section order: u8 schedule (0 or a present id),
//                 u8 conditions (2 bits per action slot j at bit 2j:
//                 0 OK, 1 KO, 2 ALWAYS; 3 and slots >= action_count are zero)
#pragma once
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define SKAP_V6_SCHEDULES 4u
#define SKAP_V6_WINDOWS 4u
#define SKAP_V6_NAME_MAX 47u
// Worst-case extension: count, then four full schedules, then two bytes per rule.
#define SKAP_V6_SCHEDULE_TABLE_MAX (1u + SKAP_V6_SCHEDULES * (1u + 1u + SKAP_V6_NAME_MAX + 1u + SKAP_V6_WINDOWS * 5u))
#define SKAP_V6_EXTENSION_MAX(rules) (SKAP_V6_SCHEDULE_TABLE_MAX + 2u * (rules))

typedef struct { uint8_t days; uint16_t start, end; } skap_v6_window_t;
typedef struct {
    uint8_t id, window_count;
    char name[SKAP_V6_NAME_MAX + 1u];
    skap_v6_window_t windows[SKAP_V6_WINDOWS];
} skap_v6_schedule_t;
typedef struct { uint8_t schedule, conditions; } skap_v6_rule_t;

static uint32_t skap_v6_crc(const uint8_t *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return ~crc;
}

static size_t skap_v6_put_crc(uint8_t *out, size_t body)
{
    const uint32_t crc = skap_v6_crc(out, body);
    for (unsigned i = 0; i < 4; i++) out[body + i] = (uint8_t)(crc >> (8u * i));
    return body + 4u;
}

// Appends the extension to a v5 image of `size` bytes (CRC included) and returns
// the v6 size. `rules` must list rule_count entries.
static size_t skap_v6_from_v5(const uint8_t *v5, size_t size, uint8_t *out, size_t capacity,
                              const skap_v6_schedule_t *schedules, size_t schedule_count,
                              const skap_v6_rule_t *rules, size_t rule_count)
{
    assert(size >= 10u && v5[4] == 5u && schedule_count <= SKAP_V6_SCHEDULES);
    size_t n = size - 4u;
    assert(capacity >= n + SKAP_V6_EXTENSION_MAX(rule_count) + 4u);
    memcpy(out, v5, n);
    out[4] = 6u;
    out[n++] = (uint8_t)schedule_count;
    for (size_t i = 0; i < schedule_count; i++) {
        const skap_v6_schedule_t *s = &schedules[i];
        const size_t length = strlen(s->name);
        assert(s->id >= 1u && s->id <= SKAP_V6_SCHEDULES && length >= 1u && length <= SKAP_V6_NAME_MAX);
        assert(s->window_count >= 1u && s->window_count <= SKAP_V6_WINDOWS);
        out[n++] = s->id;
        out[n++] = (uint8_t)length;
        memcpy(out + n, s->name, length);
        n += length;
        out[n++] = s->window_count;
        for (size_t w = 0; w < s->window_count; w++) {
            const skap_v6_window_t *x = &s->windows[w];
            assert(x->days && !(x->days & 0x80u) && x->start < 1440u && x->end < 1440u && x->start != x->end);
            out[n++] = x->days;
            out[n++] = (uint8_t)x->start; out[n++] = (uint8_t)(x->start >> 8);
            out[n++] = (uint8_t)x->end; out[n++] = (uint8_t)(x->end >> 8);
        }
    }
    for (size_t i = 0; i < rule_count; i++) {
        out[n++] = rules[i].schedule;
        out[n++] = rules[i].conditions;
    }
    return skap_v6_put_crc(out, n);
}
