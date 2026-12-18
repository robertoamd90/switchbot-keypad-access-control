// SPDX-License-Identifier: GPL-3.0-only
#define _POSIX_C_SOURCE 200809L
#include "access_expand.h"
#include "cJSON.h"
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    VAR_EVENT_ID = 0,
    VAR_CREDENTIAL,
    VAR_KEYPAD,
    VAR_METHOD,
    VAR_TIMESTAMP,
    VAR_DECISION,
    VAR_REASON,
    VAR_PROFILE,
};
#define DECISION_TEXT_MAX 7u  // "allowed"
#define REASON_TEXT_MAX 16u   // "outside_schedule"
const char *access_expand_decision_text(skac_decision_t decision)
{
    return decision == SKAC_DECISION_ALLOW ? "allowed" : "denied";
}
const char *access_expand_reason_text(skac_decision_t decision)
{
    return decision == SKAC_DENY_DISABLED_CREDENTIAL ? "disabled"
           : decision == SKAC_DENY_OUTSIDE_SCHEDULE  ? "outside_schedule"
           : decision == SKAC_DENY_NO_CLOCK          ? "no_clock"
                                                     : "";
}

static bool header_name_char(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           strchr("!#$%&'*+-.^_`|~", c) != NULL;
}

static bool name_equals_ci(const char *a, size_t length, const char *b)
{
    if (strlen(b) != length) return false;
    for (size_t i = 0; i < length; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}

static bool header_forbidden(const char *name, size_t length)
{
    return name_equals_ci(name, length, "host") ||
           name_equals_ci(name, length, "content-length") ||
           name_equals_ci(name, length, "transfer-encoding") ||
           name_equals_ci(name, length, "connection");
}

static bool header_value_char_valid(unsigned char c)
{
    return (c >= 0x20u && c != 0x7fu) || c == '\t';
}

const char *access_expand_method_text(skac_method_t method, bool lock_event, bool manual_test)
{
    if (manual_test) return "Manual test";
    if (lock_event) return "Lock";
    switch (method) {
    case SKAC_METHOD_PIN: return "PIN";
    case SKAC_METHOD_NFC: return "NFC";
    case SKAC_METHOD_FINGERPRINT: return "Fingerprint";
    default: return "";
    }
}

bool access_expand_format_timestamp(int64_t wall_time_ms, bool available,
                                    char *out, size_t capacity)
{
    if (!out || capacity == 0) return false;
    out[0] = 0;
    if (!available || wall_time_ms < ACCESS_WALL_TIME_MIN_SEC * INT64_C(1000)) return true;
    const int64_t sec_i64 = wall_time_ms / INT64_C(1000);
    const int64_t ms_part = wall_time_ms % INT64_C(1000);
    if (sec_i64 < ACCESS_WALL_TIME_MIN_SEC || ms_part < 0 ||
        sec_i64 > INT64_C(253402300799))
        return true;
    const time_t sec = (time_t)sec_i64;
    struct tm utc;
    if (!gmtime_r(&sec, &utc)) return true;
    const int year = utc.tm_year + 1900;
    if (year < 2024 || year > 9999) return true;
    if (capacity < ACCESS_TIMESTAMP_SIZE) return false;
    const int n = snprintf(out, capacity, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                           year, utc.tm_mon + 1, utc.tm_mday,
                           utc.tm_hour, utc.tm_min, utc.tm_sec, (int)ms_part);
    if (n != 24 || (size_t)n >= capacity) {
        out[0] = 0;
        return false;
    }
    return true;
}

static int match_variable(const char *name, size_t length)
{
    if (length == 8u && !memcmp(name, "event_id", 8u)) return VAR_EVENT_ID;
    if (length == 10u && !memcmp(name, "credential", 10u)) return VAR_CREDENTIAL;
    if (length == 6u && !memcmp(name, "keypad", 6u)) return VAR_KEYPAD;
    if (length == 6u && !memcmp(name, "method", 6u)) return VAR_METHOD;
    if (length == 9u && !memcmp(name, "timestamp", 9u)) return VAR_TIMESTAMP;
    if (length == 8u && !memcmp(name, "decision", 8u)) return VAR_DECISION;
    if (length == 6u && !memcmp(name, "reason", 6u)) return VAR_REASON;
    if (length == 7u && !memcmp(name, "profile", 7u)) return VAR_PROFILE;
    return -1;
}

static size_t worst_case_var_length(int var_id, skac_escape_mode_t mode)
{
    switch (var_id) {
    case VAR_EVENT_ID:
        return ACCESS_EVENT_ID_MAX;
    case VAR_CREDENTIAL:
        // Valid labels reject control characters (< 0x20, 0x7f), so worst-case
        // JSON string escaping doubles every character ('"' or '\\').
        return mode == SKAC_ESCAPE_JSON ? ACCESS_CREDENTIAL_MAX * 2u : ACCESS_CREDENTIAL_MAX;
    case VAR_KEYPAD:
        return mode == SKAC_ESCAPE_JSON ? ACCESS_KEYPAD_MAX * 2u : ACCESS_KEYPAD_MAX;
    case VAR_PROFILE:
        return mode == SKAC_ESCAPE_JSON ? ACCESS_PROFILE_MAX * 2u : ACCESS_PROFILE_MAX;
    case VAR_METHOD:
        return ACCESS_METHOD_TEXT_MAX;
    case VAR_TIMESTAMP:
        return ACCESS_TIMESTAMP_SIZE - 1u;
    case VAR_DECISION:
        return DECISION_TEXT_MAX;
    case VAR_REASON:
        return REASON_TEXT_MAX;
    default:
        return 0;
    }
}

static access_expand_status_t append_byte(char *out, size_t capacity, size_t *used,
                                          char ch, bool header_value)
{
    if (header_value && !header_value_char_valid((unsigned char)ch))
        return ACCESS_EXPAND_INVALID_HEADER;
    if (*used >= capacity - 1u) return ACCESS_EXPAND_OVERFLOW;
    if (out) out[*used] = ch;
    ++(*used);
    return ACCESS_EXPAND_OK;
}

static access_expand_status_t append_raw(char *out, size_t capacity, size_t *used,
                                         const char *text, size_t length, bool header_value)
{
    for (size_t i = 0; i < length; i++) {
        const access_expand_status_t st = append_byte(out, capacity, used, text[i], header_value);
        if (st != ACCESS_EXPAND_OK) return st;
    }
    return ACCESS_EXPAND_OK;
}

static access_expand_status_t append_json_escaped(char *out, size_t capacity, size_t *used,
                                                  const char *value)
{
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        const unsigned char c = *p;
        if (c == '"' || c == '\\') {
            const char seq[2] = {'\\', (char)c};
            const access_expand_status_t st = append_raw(out, capacity, used, seq, 2u, false);
            if (st != ACCESS_EXPAND_OK) return st;
        } else if (c == '\b' || c == '\f' || c == '\n' || c == '\r' || c == '\t') {
            const char esc = c == '\b' ? 'b' : c == '\f' ? 'f' : c == '\n' ? 'n' : c == '\r' ? 'r' : 't';
            const char seq[2] = {'\\', esc};
            const access_expand_status_t st = append_raw(out, capacity, used, seq, 2u, false);
            if (st != ACCESS_EXPAND_OK) return st;
        } else if (c < 0x20u) {
            char seq[7];
            snprintf(seq, sizeof(seq), "\\u%04x", (unsigned)c);
            const access_expand_status_t st = append_raw(out, capacity, used, seq, 6u, false);
            if (st != ACCESS_EXPAND_OK) return st;
        } else {
            const access_expand_status_t st = append_byte(out, capacity, used, (char)c, false);
            if (st != ACCESS_EXPAND_OK) return st;
        }
    }
    return ACCESS_EXPAND_OK;
}

static const char *resolve_variable(int var_id, const access_expand_context_t *ctx,
                                    char event_buf[ACCESS_EVENT_ID_MAX + 1u],
                                    char ts_buf[ACCESS_TIMESTAMP_SIZE])
{
    switch (var_id) {
    case VAR_EVENT_ID:
        snprintf(event_buf, ACCESS_EVENT_ID_MAX + 1u, "%016" PRIx64 "-%" PRIu64,
                 ctx->event.boot, ctx->event.sequence);
        return event_buf;
    case VAR_CREDENTIAL:
        return ctx->credential ? ctx->credential : "";
    case VAR_KEYPAD:
        return ctx->keypad ? ctx->keypad : "";
    case VAR_PROFILE:
        return ctx->profile ? ctx->profile : "";
    case VAR_METHOD:
        return ctx->method ? ctx->method : "";
    case VAR_TIMESTAMP:
        access_expand_format_timestamp(ctx->wall_time_ms, ctx->wall_time_available,
                                       ts_buf, ACCESS_TIMESTAMP_SIZE);
        return ts_buf;
    case VAR_DECISION:
        return access_expand_decision_text(ctx->decision);
    case VAR_REASON:
        return access_expand_reason_text(ctx->decision);
    default:
        return "";
    }
}

static access_expand_status_t expand_slice(const char *input, size_t input_len,
                                           skac_escape_mode_t mode, bool header_value,
                                           char *out, size_t capacity, size_t *used,
                                           const access_expand_context_t *ctx, bool worst_case)
{
    char event_buf[ACCESS_EVENT_ID_MAX + 1u];
    char ts_buf[ACCESS_TIMESTAMP_SIZE];
    for (size_t i = 0; i < input_len;) {
        if (input[i] == '\\') {
            size_t run = 1;
            while (i + run < input_len && input[i + run] == '\\') ++run;
            if (i + run + 1u < input_len && input[i + run] == '$' && input[i + run + 1u] == '{') {
                // Consecutive backslashes immediately preceding "${":
                // each pair yields one literal backslash; an odd trailing backslash
                // escapes "${" into literal "${" without variable parsing.
                const size_t emitted = run / 2u;
                for (size_t k = 0; k < emitted; k++) {
                    const access_expand_status_t st = append_byte(out, capacity, used, '\\', header_value);
                    if (st != ACCESS_EXPAND_OK) return st;
                }
                i += run;
                if (run & 1u) {
                    const access_expand_status_t st = append_raw(out, capacity, used, "${", 2u, header_value);
                    if (st != ACCESS_EXPAND_OK) return st;
                    i += 2u;
                }
                continue;
            }
            // Backslashes not immediately preceding "${" stay verbatim (preserving JSON escapes).
            for (size_t k = 0; k < run; k++) {
                const access_expand_status_t st = append_byte(out, capacity, used, '\\', header_value);
                if (st != ACCESS_EXPAND_OK) return st;
            }
            i += run;
            continue;
        }
        if (input[i] == '$' && i + 1u < input_len && input[i + 1u] == '{') {
            const size_t start = i + 2u;
            size_t end = start;
            while (end < input_len && input[end] != '}') ++end;
            if (end == input_len || end == start) return ACCESS_EXPAND_INVALID_SYNTAX;
            const int var_id = match_variable(input + start, end - start);
            if (var_id < 0) return ACCESS_EXPAND_UNKNOWN_VAR;
            if (worst_case) {
                const size_t wlen = worst_case_var_length(var_id, mode);
                if (wlen > capacity - 1u - *used) return ACCESS_EXPAND_OVERFLOW;
                *used += wlen;
            } else {
                const char *val = resolve_variable(var_id, ctx, event_buf, ts_buf);
                const access_expand_status_t st = mode == SKAC_ESCAPE_JSON
                    ? append_json_escaped(out, capacity, used, val)
                    : append_raw(out, capacity, used, val, strlen(val), header_value);
                if (st != ACCESS_EXPAND_OK) return st;
            }
            i = end + 1u;
            continue;
        }
        const access_expand_status_t st = append_byte(out, capacity, used, input[i], header_value);
        if (st != ACCESS_EXPAND_OK) return st;
        ++i;
    }
    return ACCESS_EXPAND_OK;
}

access_expand_status_t access_expand_body(const char *input, skac_escape_mode_t mode,
                                          char *out, size_t capacity,
                                          const access_expand_context_t *ctx,
                                          size_t *length)
{
    if (out && capacity) out[0] = 0;
    if (length) *length = 0;
    if (!input || !capacity || !ctx || mode > SKAC_ESCAPE_JSON)
        return ACCESS_EXPAND_INVALID_SYNTAX;
    size_t used = 0;
    const access_expand_status_t st = expand_slice(input, strlen(input), mode, false,
                                                   out, capacity, &used, ctx, false);
    if (st != ACCESS_EXPAND_OK) {
        if (out) out[0] = 0;
        return st;
    }
    if (out) out[used] = 0;
    if (length) *length = used;
    return ACCESS_EXPAND_OK;
}

static bool valid_json_document(const char *text)
{
    if (!text || !*text) return false;
    const char *end = NULL;
    cJSON *parsed = cJSON_ParseWithOpts(text, &end, false);
    if (!parsed) return false;
    while (end && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) ++end;
    const bool complete = end && *end == '\0';
    cJSON_Delete(parsed);
    return complete;
}

access_expand_status_t access_expand_validate_body(const char *input, skac_escape_mode_t mode,
                                                   size_t max_expanded)
{
    if (!input || mode > SKAC_ESCAPE_JSON) return ACCESS_EXPAND_INVALID_SYNTAX;
    size_t worst_used = 0;
    const access_expand_status_t worst = expand_slice(input, strlen(input), mode, false,
                                                      NULL, max_expanded + 1u, &worst_used, NULL, true);
    if (worst != ACCESS_EXPAND_OK) return worst;
    if (mode != SKAC_ESCAPE_JSON) return ACCESS_EXPAND_OK;

    // Probe values start with non-JSON-escape characters ('0', 'x', 'F', '2')
    // and include '"' and '\\' so unquoted or mis-escaped variables fail parsing.
    const access_expand_context_t populated = {
        .event = {.boot = UINT64_C(0x0123456789abcdef), .sequence = 42},
        .credential = "x\"\\",
        .profile = "x\"\\",
        .keypad = "x\"\\",
        .method = "Fingerprint",
        .wall_time_ms = INT64_C(1776000000123),
        .wall_time_available = true,
        .decision = SKAC_DENY_OUTSIDE_SCHEDULE,
    };
    const access_expand_context_t empty_optional = {
        .event = {.boot = UINT64_C(0x0123456789abcdef), .sequence = 42},
        .credential = "",
        .profile = "",
        .keypad = "",
        .method = "Manual test",
        .wall_time_ms = 0,
        .wall_time_available = false,
        .decision = SKAC_DECISION_ALLOW,
    };
    size_t probe_len = 0;
    access_expand_status_t st = access_expand_body(input, SKAC_ESCAPE_JSON, NULL,
                                                   max_expanded + 1u, &populated, &probe_len);
    if (st != ACCESS_EXPAND_OK) return st;
    char *buf = malloc(probe_len + 1u);
    if (!buf) return ACCESS_EXPAND_OVERFLOW;
    st = access_expand_body(input, SKAC_ESCAPE_JSON, buf, probe_len + 1u, &populated, NULL);
    bool valid = st == ACCESS_EXPAND_OK && valid_json_document(buf);
    if (valid) {
        st = access_expand_body(input, SKAC_ESCAPE_JSON, buf, probe_len + 1u, &empty_optional, NULL);
        valid = st == ACCESS_EXPAND_OK && valid_json_document(buf);
    }
    free(buf);
    return valid ? ACCESS_EXPAND_OK : ACCESS_EXPAND_INVALID_JSON;
}

static access_expand_status_t expand_headers_internal(const char *input, char *out, size_t capacity,
                                                      const access_expand_context_t *ctx,
                                                      bool worst_case, size_t *length)
{
    if (out && capacity) out[0] = 0;
    if (length) *length = 0;
    if (!input || !capacity || (!worst_case && !ctx))
        return ACCESS_EXPAND_INVALID_HEADER;
    if (!*input) return ACCESS_EXPAND_OK;
    if (strchr(input, '\r')) return ACCESS_EXPAND_INVALID_HEADER;
    size_t used = 0;
    const char *p = input;
    while (*p) {
        if (p != input) {
            // Emit separator between lines (never using header_value char check).
            if (used >= capacity - 1u) { if (out) out[0] = 0; return ACCESS_EXPAND_OVERFLOW; }
            if (out) out[used] = '\n';
            ++used;
        }
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        if (end == p) { if (out) out[0] = 0; return ACCESS_EXPAND_INVALID_HEADER; }
        const char *colon = memchr(p, ':', (size_t)(end - p));
        if (!colon || colon == p) { if (out) out[0] = 0; return ACCESS_EXPAND_INVALID_HEADER; }
        const size_t name_len = (size_t)(colon - p);
        for (size_t i = 0; i < name_len; i++) {
            if (!header_name_char((unsigned char)p[i])) {
                if (out) out[0] = 0;
                return ACCESS_EXPAND_INVALID_HEADER;
            }
        }
        if (header_forbidden(p, name_len)) {
            if (out) out[0] = 0;
            return ACCESS_EXPAND_INVALID_HEADER;
        }
        const char *val = colon + 1;
        while (val < end && (*val == ' ' || *val == '\t')) ++val;
        // Header name, colon and leading horizontal whitespace stay strictly literal.
        const size_t prefix_len = (size_t)(val - p);
        if (prefix_len > capacity - 1u - used) { if (out) out[0] = 0; return ACCESS_EXPAND_OVERFLOW; }
        if (out) memcpy(out + used, p, prefix_len);
        used += prefix_len;
        const size_t val_len = (size_t)(end - val);
        if (name_equals_ci(p, name_len, "authorization")) {
            // Authorization and managed Bearer headers stay strictly literal.
            const access_expand_status_t st = append_raw(out, capacity, &used, val, val_len, true);
            if (st != ACCESS_EXPAND_OK) { if (out) out[0] = 0; return st; }
        } else {
            const access_expand_status_t st = expand_slice(val, val_len, SKAC_ESCAPE_TEXT, true,
                                                           out, capacity, &used, ctx, worst_case);
            if (st != ACCESS_EXPAND_OK) { if (out) out[0] = 0; return st; }
        }
        if (!*end) break;
        if (!end[1]) { if (out) out[0] = 0; return ACCESS_EXPAND_INVALID_HEADER; }
        p = end + 1;
    }
    if (out) out[used] = 0;
    if (length) *length = used;
    return ACCESS_EXPAND_OK;
}

access_expand_status_t access_expand_headers(const char *input, char *out, size_t capacity,
                                             const access_expand_context_t *ctx,
                                             size_t *length)
{
    return expand_headers_internal(input, out, capacity, ctx, false, length);
}

access_expand_status_t access_expand_validate_headers(const char *input, size_t max_expanded)
{
    return expand_headers_internal(input, NULL, max_expanded + 1u, NULL, true, NULL);
}
