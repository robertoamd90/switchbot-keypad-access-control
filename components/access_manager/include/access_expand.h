// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "skac_access.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACCESS_MQTT_EXPANDED_MAX 2048u
#define ACCESS_TIMESTAMP_SIZE 25u      // "YYYY-MM-DDTHH:MM:SS.mmmZ" + NUL
#define ACCESS_KEYPAD_NAME_SIZE 64u    // matches TOUCH_NAME_SIZE
#define ACCESS_WALL_TIME_MIN_SEC INT64_C(1704067200) // 2024-01-01T00:00:00Z
#define ACCESS_EVENT_ID_MAX 37u        // 16 hex + '-' + 20 decimal digits
#define ACCESS_METHOD_TEXT_MAX 11u     // "Fingerprint" / "Manual test"
#define ACCESS_CREDENTIAL_MAX (SKAC_CREDENTIAL_LABEL_SIZE - 1u)
#define ACCESS_KEYPAD_MAX (ACCESS_KEYPAD_NAME_SIZE - 1u)
#define ACCESS_PROFILE_MAX (SKAC_PROFILE_NAME_SIZE - 1u)

typedef struct {
    skac_event_id_t event;
    const char *credential; // NULL or NUL-terminated label ("" if missing/manual)
    const char *profile;    // NULL or planning profile name ("" if none/manual), ADR-045
    const char *keypad;     // NULL or NUL-terminated friendly name or MAC ("" if manual)
    const char *method;     // "PIN", "NFC", "Fingerprint", "Lock", "Manual test"
    int64_t wall_time_ms;
    bool wall_time_available;
    // Captured at dispatch (ADR-041): ${decision} allowed/denied, ${reason}
    // empty, disabled, outside_schedule or no_clock. Manual Test is ALLOW.
    skac_decision_t decision;
} access_expand_context_t;

typedef enum {
    ACCESS_EXPAND_OK = 0,
    ACCESS_EXPAND_INVALID_SYNTAX,
    ACCESS_EXPAND_UNKNOWN_VAR,
    ACCESS_EXPAND_OVERFLOW,
    ACCESS_EXPAND_INVALID_JSON,
    ACCESS_EXPAND_INVALID_HEADER,
} access_expand_status_t;

const char *access_expand_decision_text(skac_decision_t decision);
const char *access_expand_reason_text(skac_decision_t decision);
const char *access_expand_method_text(skac_method_t method, bool lock_event, bool manual_test);
bool access_expand_format_timestamp(int64_t wall_time_ms, bool available,
                                    char *out, size_t capacity);

// Body / MQTT payload expansion (Text or JSON string escaping mode).
// If out is NULL, computes exact expanded byte length without writing.
access_expand_status_t access_expand_body(const char *input, skac_escape_mode_t mode,
                                          char *out, size_t capacity,
                                          const access_expand_context_t *ctx,
                                          size_t *length);

// Worst-case validation for HTTP body or MQTT payload (syntax, worst-case length
// against declared metadata limits, and JSON structure when mode == SKAC_ESCAPE_JSON).
access_expand_status_t access_expand_validate_body(const char *input, skac_escape_mode_t mode,
                                                   size_t max_expanded);

// HTTP custom header expansion: substitutes custom header values in Text mode only.
// Header names and Authorization lines stay strictly literal. Rejects control
// characters, header-line injection and forbidden headers.
// If out is NULL, computes exact expanded byte length without writing.
access_expand_status_t access_expand_headers(const char *input, char *out, size_t capacity,
                                             const access_expand_context_t *ctx,
                                             size_t *length);

// Worst-case HTTP headers validation (header names/forbidden checks, template syntax,
// and worst-case expanded length <= max_expanded).
access_expand_status_t access_expand_validate_headers(const char *input, size_t max_expanded);
