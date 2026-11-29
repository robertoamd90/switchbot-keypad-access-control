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
typedef struct {
    uint16_t retention, count;
    uint64_t serial;
    access_history_record_t records[];
} access_history_ring_t;
// Pure bounded ring/codec; the native adapter owns persistence and locking.
size_t access_history_ring_bytes(unsigned retention);
void access_history_ring_init(access_history_ring_t *, unsigned retention);
bool access_history_ring_append(access_history_ring_t *, const access_history_record_t *);
bool access_history_ring_retention(access_history_ring_t *, unsigned retention);
void access_history_ring_clear(access_history_ring_t *, uint64_t keypad);
#define ACCESS_HISTORY_WIRE_MAX (24u + ACCESS_HISTORY_MAX * 224u)
bool access_history_encode(const access_history_ring_t *, uint8_t *, size_t, size_t *);
// Output must have ring_bytes(retention) capacity. Failure clears that output.
bool access_history_decode(const uint8_t *, size_t, access_history_ring_t *, unsigned retention);
// One circular NVS slot, with the same versioned explicit wire fields and CRC.
#define ACCESS_HISTORY_RECORD_WIRE_SIZE 248u
#define ACCESS_HISTORY_RECORD_WIRE_V1_SIZE 232u
bool access_history_record_encode(const access_history_record_t *, uint8_t *, size_t);
bool access_history_record_decode(const uint8_t *, size_t, access_history_record_t *);
#ifdef ESP_PLATFORM
#include "esp_err.h"
#include "cJSON.h"
esp_err_t access_history_start(void);
// Zero-wait queue copy. A full queue loses history, never delays local actions.
bool access_history_record(const access_history_record_t *);
cJSON *access_history_export(void);
cJSON *access_history_export_for(uint64_t keypad, unsigned offset);
esp_err_t access_history_configure(unsigned retention);
// Administration only. Persists the removal before returning; never local path.
esp_err_t access_history_clear(uint64_t keypad);
// Administration/update only. Ordinary background persistence batches at 10 s.
esp_err_t access_history_flush(void);
#endif
