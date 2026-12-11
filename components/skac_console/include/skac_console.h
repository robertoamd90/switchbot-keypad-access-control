// SPDX-License-Identifier: GPL-3.0-only
// Adapted from BluButtonBridge console_manager at
// bf5822b2f4822e2722da7d9a2818482e5dfdd87b. See THIRD_PARTY_NOTICES.md.
#ifndef SKAC_CONSOLE_H
#define SKAC_CONSOLE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SKAC_CONSOLE_MAX_LINES 48u
#define SKAC_CONSOLE_LINE_SIZE 160u
#define SKAC_CONSOLE_READ_BATCH 8u

typedef enum {
    SKAC_DIAG_UNKNOWN = 0,
    SKAC_DIAG_CONFIG_MISSING,
    SKAC_DIAG_CONFIG_REJECTED,
    SKAC_DIAG_STORAGE_UNAVAILABLE,
    SKAC_DIAG_HARDWARE_UNCONFIRMED,
    SKAC_DIAG_FOUNDATION_READY,
    SKAC_DIAG_OUTPUT_FAULT,
    SKAC_DIAG_INPUT_REJECTED,
    SKAC_DIAG_NETWORK_UNAVAILABLE,
    SKAC_DIAG_MQTT_DROPPED,
    SKAC_DIAG_CRYPTO_CHECK_FAILED,
    SKAC_DIAG_CRYPTO_CHECK_PASSED,
    SKAC_DIAG_CONFIG_SAVED,
    SKAC_DIAG_KEYPAD_ASSOCIATED,
    SKAC_DIAG_KEYPAD_EVENT_RECEIVED,
    SKAC_DIAG_OTA_STARTED,
    SKAC_DIAG_OTA_FAILED,
    SKAC_DIAG_OTA_STAGED,
    SKAC_DIAG_TOUCH_REJECT_EXPIRED,
    SKAC_DIAG_TOUCH_REJECT_ORDER,
    SKAC_DIAG_TOUCH_REJECT_HEADER,
    SKAC_DIAG_TOUCH_REJECT_LENGTH,
    SKAC_DIAG_TOUCH_REJECT_LIMIT,
    SKAC_DIAG_TOUCH_REJECT_AUTH_POLL,
    SKAC_DIAG_TOUCH_REJECT_AUTH_ACTION,
    SKAC_DIAG_TOUCH_REJECT_COMMAND,
    SKAC_DIAG_TOUCH_REJECT_INTERNAL,
    SKAC_DIAG_COUNT
} skac_diagnostic_code_t;
typedef struct {
    uint64_t seq;
    uint64_t monotonic_ms;
    skac_diagnostic_code_t code;
    char text[SKAC_CONSOLE_LINE_SIZE];
} skac_console_line_t;

// Only audited fixed messages: no arbitrary strings, printf hooks or frame data.
// Thread-safe bounded RAM operation, no I/O/heap. Not for ISR use.
bool skac_console_emit(skac_diagnostic_code_t code, uint64_t monotonic_ms);
// Cursor is the NEXT sequence to fetch, 0 requests the current retained snapshot.
// At most READ_BATCH records per call to bound lock time; repeated calls drain.
// Cursor belongs to this boot/ring instance; future SSE must bind it to boot ID.
size_t skac_console_get_since(uint64_t *cursor, skac_console_line_t *out,
                             size_t max_count, bool *dropped);
#endif
