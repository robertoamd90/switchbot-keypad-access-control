// SPDX-License-Identifier: GPL-3.0-only
// Adapted from BluButtonBridge components/console_manager/console_manager.c
// at bf5822b2f4822e2722da7d9a2818482e5dfdd87b, GPL version 3.
// SKAC modifications: fixed audited messages instead of global vprintf capture;
// uint64 cursors, timestamp/code metadata, bounded read batches, future-cursor
// recovery, saturation handling, compact ring entries and a host mutex adapter.
// See notices inventory.
#include "skac_console.h"
#include <string.h>
#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
#define LOCK() portENTER_CRITICAL(&s_lock)
#define UNLOCK() portEXIT_CRITICAL(&s_lock)
#else
#include <pthread.h>
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() ((void)pthread_mutex_lock(&s_lock))
#define UNLOCK() ((void)pthread_mutex_unlock(&s_lock))
#endif

typedef struct {
    uint64_t seq;
    uint64_t monotonic_ms;
    skac_diagnostic_code_t code;
} console_entry_t;

static console_entry_t s_lines[SKAC_CONSOLE_MAX_LINES];
static size_t s_head = 0;
static size_t s_count = 0;
static uint64_t s_next_seq = 1;
static const char *const messages[SKAC_DIAG_COUNT] = {
    NULL,
    "No saved access configuration",
    "Configuration rejected; outputs disabled",
    "Configuration storage unavailable; outputs disabled",
    "Hardware unconfirmed or unsafe; outputs disabled",
    "Local access services ready",
    "Output provider fault; executor disarmed",
    "Input rejected by validation policy",
    "Network unavailable",
    "Optional MQTT notification dropped",
    "Cryptographic startup check failed; service disabled",
    "Cryptographic primitive startup check completed",
    "Access configuration saved",
    "Keypad association saved",
    "Verified keypad event received",
    "Firmware update started; outputs inactive",
    "Firmware update failed; current image retained",
    "Firmware update staged",
    "Keypad frame rejected: connection time limit reached",
    "Keypad frame rejected: unexpected in this exchange step",
    "Keypad frame rejected: unrecognized header",
    "Keypad frame rejected: unexpected length",
    "Keypad poll rejected: poll limit reached",
    "Keypad poll rejected: authentication failed",
    "Keypad action rejected: authentication failed",
    "Keypad frame rejected: unsupported command",
    "Keypad frame rejected: internal error"
};

bool skac_console_emit(skac_diagnostic_code_t code, uint64_t now)
{
    if ((unsigned)code == 0 || (unsigned)code >= SKAC_DIAG_COUNT) return false;
    if (strlen(messages[code]) >= SKAC_CONSOLE_LINE_SIZE) return false;
    LOCK();
    if (s_next_seq == UINT64_MAX) { UNLOCK(); return false; }
    s_lines[s_head] = (console_entry_t){.seq = s_next_seq++, .monotonic_ms = now, .code = code};
    s_head = (s_head + 1) % SKAC_CONSOLE_MAX_LINES;
    if (s_count < SKAC_CONSOLE_MAX_LINES) s_count++;
    UNLOCK();
    return true;
}
size_t skac_console_get_since(uint64_t *cursor, skac_console_line_t *out,
                             size_t max_count, bool *dropped)
{
    if (dropped) *dropped = false;
    if (!cursor || !out || max_count == 0) return 0;
    if (max_count > SKAC_CONSOLE_READ_BATCH) max_count = SKAC_CONSOLE_READ_BATCH;
    LOCK();
    const uint64_t oldest_seq = s_next_seq - (uint64_t)s_count;
    const bool lost = *cursor != 0 && (*cursor < oldest_seq || *cursor > s_next_seq);
    uint64_t seq = (*cursor == 0 || lost) ? oldest_seq : *cursor;
    size_t produced = 0;
    while (seq < s_next_seq && produced < max_count) {
        const size_t offset = (size_t)(seq - oldest_seq);
        const size_t index = (s_head + SKAC_CONSOLE_MAX_LINES - s_count + offset) % SKAC_CONSOLE_MAX_LINES;
        const console_entry_t *entry = &s_lines[index];
        out[produced].seq = entry->seq;
        out[produced].monotonic_ms = entry->monotonic_ms;
        out[produced].code = entry->code;
        ++produced;
        ++seq;
    }
    *cursor = seq;
    if (dropped) *dropped = lost;
    UNLOCK();
    // The caller owns this batch. The ring may wrap while we copy the fixed text.
    for (size_t i = 0; i < produced; ++i)
        strncpy(out[i].text, messages[out[i].code], sizeof(out[i].text));
    return produced;
}
