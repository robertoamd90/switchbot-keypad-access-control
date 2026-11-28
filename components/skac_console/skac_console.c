// SPDX-License-Identifier: GPL-3.0-only
// Adapted from BluButtonBridge components/console_manager/console_manager.c
// at bf5822b2f4822e2722da7d9a2818482e5dfdd87b, GPL version 3.
// SKAC modifications: fixed audited messages instead of global vprintf capture;
// uint64 cursors, timestamp/code metadata, bounded read batches, future-cursor
// recovery, saturation handling and a host mutex adapter. See notices inventory.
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

static skac_console_line_t s_lines[SKAC_CONSOLE_MAX_LINES];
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
    "Firmware update staged"
};

bool skac_console_emit(skac_diagnostic_code_t code, uint64_t now)
{
    if ((unsigned)code == 0 || (unsigned)code >= SKAC_DIAG_COUNT) return false;
    const char *line = messages[code];
    const size_t length = strlen(line);
    if (length >= SKAC_CONSOLE_LINE_SIZE) return false;
    LOCK();
    if (s_next_seq == UINT64_MAX) { UNLOCK(); return false; }
    skac_console_line_t *slot = &s_lines[s_head];
    slot->seq = s_next_seq++;
    slot->monotonic_ms = now;
    slot->code = code;
    memset(slot->text, 0, sizeof(slot->text));
    memcpy(slot->text, line, length);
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
        out[produced++] = s_lines[index];
        ++seq;
    }
    *cursor = seq;
    if (dropped) *dropped = lost;
    UNLOCK();
    return produced;
}
