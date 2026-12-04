// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define ACCESS_HISTORY_MAX 128u
#define ACCESS_HISTORY_DEFAULT 32u
#define ACCESS_HISTORY_LABEL_SIZE 48u
#define ACCESS_HISTORY_ACTION_SIZE 96u
// Caller snapshots public names/outcomes only. Never pass PINs, NFC contents,
// keys, tokens, passwords, MQTT payloads or confidential protocol frames.
typedef struct {
    uint64_t boot_id, sequence, keypad, uptime_ms, history_id;
    int64_t wall_time_ms;
    uint32_t generation, reference;
    uint32_t action_ids[4];
    // Executor outcomes: 0 not run, 1 applied, 2 pulse ignored, 3 MQTT queued,
    // 4 MQTT dropped, 5 provider failed, 6 skipped after an output fault.
    uint8_t action_outcomes[4];
    uint8_t method, decision, action_count;
    bool failed, time_valid, action_ids_known;
    // Explicit administrator test of one saved action; has no keypad identity.
    bool manual_test;
    char label[ACCESS_HISTORY_LABEL_SIZE], actions[ACCESS_HISTORY_ACTION_SIZE];
} access_history_record_t;
bool access_history_retention_valid(unsigned retention);
// Records live only in flash slot r<ID % MAX>. Fill newest-first slots of the
// retained window from the RAM slot-ID index; returns at most retention.
size_t access_history_retained(const uint64_t ids[ACCESS_HISTORY_MAX], uint64_t serial, unsigned retention,
                               uint8_t order[ACCESS_HISTORY_MAX]);
// One circular NVS slot, with the same versioned explicit wire fields and CRC.
#define ACCESS_HISTORY_RECORD_WIRE_SIZE 248u
#define ACCESS_HISTORY_RECORD_WIRE_V1_SIZE 232u
bool access_history_record_encode(const access_history_record_t *, uint8_t *, size_t);
bool access_history_record_decode(const uint8_t *, size_t, access_history_record_t *);
#ifdef ESP_PLATFORM
#include "esp_err.h"
esp_err_t access_history_start(void);
// Zero-wait queue copy. A full queue loses history, never delays local actions.
bool access_history_record(const access_history_record_t *);
typedef bool (*access_history_write_fn)(const char *data, size_t size, void *ctx);
// Streams one JSON page (optionally one keypad) without building a JSON tree.
// Returns false before any write when history is unavailable or memory is short.
bool access_history_write_page(uint64_t keypad, unsigned offset, access_history_write_fn write, void *ctx);
esp_err_t access_history_configure(unsigned retention);
// Administration only. Persists the removal before returning; never local path.
esp_err_t access_history_clear(uint64_t keypad);
// Administration/update only. The worker persists queued records as they arrive.
esp_err_t access_history_flush(void);
#endif
