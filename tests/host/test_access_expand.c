// SPDX-License-Identifier: GPL-3.0-only
#include "access_expand.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_variables_and_escaping(void)
{
    const access_expand_context_t ctx = {
        .event = {.boot = 0xabc, .sequence = 42},
        .credential = "Alice",
        .keypad = "Front Door",
        .method = "Fingerprint",
        .wall_time_ms = INT64_C(1776000000456), // 2026-04-12T13:20:00.456Z
        .wall_time_available = true,
    };
    char out[256];
    size_t len = 0;

    // All five supported variables in Text mode.
    assert(access_expand_body("${event_id}|${credential}|${keypad}|${method}|${timestamp}",
                              SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, &len) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "0000000000000abc-42|Alice|Front Door|Fingerprint|2026-04-12T13:20:00.456Z"));
    assert(len == strlen(out));

    // Backslash escaping & literal dollar signs (old $$ escape removed).
    assert(access_expand_body("\\${credential} \\${3412312} \\${unknown} $100 $$ $$${method}",
                              SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "${credential} ${3412312} ${unknown} $100 $$ $$Fingerprint"));

    // Consecutive backslashes immediately preceding "${":
    // even N -> N/2 backslashes + expand; odd N -> (N-1)/2 backslashes + literal "${".
    assert(access_expand_body("\\\\${credential}", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "\\Alice"));
    assert(access_expand_body("\\\\\\${credential}", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "\\${credential}"));
    assert(access_expand_body("\\\\\\\\${credential}", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "\\\\Alice"));
    assert(access_expand_body("\\\\${unknown}", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_UNKNOWN_VAR);

    // Unrelated backslashes stay verbatim.
    assert(access_expand_body("C:\\temp\\$100\\n\\\"", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "C:\\temp\\$100\\n\\\""));
    assert(access_expand_body("trailing\\", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "trailing\\"));
    assert(access_expand_body("\\${", SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "${"));

    // Removed and unknown variables rejected.
    static const char *const bad_vars[] = {
        "${boot_id}", "${sequence}", "${action_id}", "${reference}",
        "${action}", "${unknown}", "${Decision}", "${pin}", "${credential }",
    };
    for (size_t i = 0; i < sizeof(bad_vars) / sizeof(bad_vars[0]); i++) {
        assert(access_expand_body(bad_vars[i], SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) ==
               ACCESS_EXPAND_UNKNOWN_VAR && !out[0]);
        assert(access_expand_validate_body(bad_vars[i], SKAC_ESCAPE_TEXT, 512) ==
               ACCESS_EXPAND_UNKNOWN_VAR);
    }

    // ${decision} and ${reason} come from the captured decision (ADR-041).
    access_expand_context_t decided = ctx;
    const struct { skac_decision_t d; const char *text; } decisions[] = {
        {SKAC_DECISION_ALLOW, "allowed/"}, {SKAC_DENY_DISABLED_CREDENTIAL, "denied/disabled"},
        {SKAC_DENY_OUTSIDE_SCHEDULE, "denied/outside_schedule"}, {SKAC_DENY_NO_CLOCK, "denied/no_clock"}};
    for (size_t i = 0; i < sizeof(decisions) / sizeof(decisions[0]); i++) {
        decided.decision = decisions[i].d;
        assert(access_expand_body("${decision}/${reason}", SKAC_ESCAPE_TEXT, out, sizeof(out), &decided, NULL) == ACCESS_EXPAND_OK);
        assert(!strcmp(out, decisions[i].text));
    }
    decided.decision = SKAC_DENY_OUTSIDE_SCHEDULE;
    assert(access_expand_body("{\"d\":\"${decision}\",\"r\":\"${reason}\"}", SKAC_ESCAPE_JSON, out, sizeof(out), &decided, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "{\"d\":\"denied\",\"r\":\"outside_schedule\"}"));
    assert(access_expand_validate_body("{\"r\":\"${reason}\"}", SKAC_ESCAPE_JSON, 512) == ACCESS_EXPAND_OK);
    assert(access_expand_validate_body("{\"r\":${reason}}", SKAC_ESCAPE_JSON, 512) == ACCESS_EXPAND_INVALID_JSON);
    assert(access_expand_validate_body("${reason}", SKAC_ESCAPE_TEXT, 15) == ACCESS_EXPAND_OVERFLOW);
    assert(access_expand_validate_body("${reason}", SKAC_ESCAPE_TEXT, 16) == ACCESS_EXPAND_OK);

    // Malformed expressions rejected.
    static const char *const malformed[] = {"${", "${}", "${event_id", "abc${method"};
    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); i++) {
        assert(access_expand_body(malformed[i], SKAC_ESCAPE_TEXT, out, sizeof(out), &ctx, NULL) ==
               ACCESS_EXPAND_INVALID_SYNTAX && !out[0]);
        assert(access_expand_validate_body(malformed[i], SKAC_ESCAPE_TEXT, 512) ==
               ACCESS_EXPAND_INVALID_SYNTAX);
    }

    // No recursive expansion of substituted metadata.
    access_expand_context_t nested = ctx;
    nested.credential = "${keypad}\\${method}${unknown}";
    assert(access_expand_body("${credential}", SKAC_ESCAPE_TEXT, out, sizeof(out), &nested, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "${keypad}\\${method}${unknown}"));

    // Unavailable / invalid clock expands timestamp to empty text.
    access_expand_context_t no_clock = ctx;
    no_clock.wall_time_available = false;
    assert(access_expand_body("[${timestamp}]", SKAC_ESCAPE_TEXT, out, sizeof(out), &no_clock, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "[]"));
    no_clock.wall_time_available = true;
    no_clock.wall_time_ms = INT64_C(1000); // before 2024-01-01
    assert(access_expand_body("[${timestamp}]", SKAC_ESCAPE_TEXT, out, sizeof(out), &no_clock, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "[]"));

    // Exact capacity and overflow.
    assert(access_expand_body("${credential}", SKAC_ESCAPE_TEXT, out, 6, &ctx, NULL) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "Alice"));
    assert(access_expand_body("${credential}", SKAC_ESCAPE_TEXT, out, 5, &ctx, NULL) == ACCESS_EXPAND_OVERFLOW && !out[0]);
    assert(access_expand_body("", SKAC_ESCAPE_TEXT, out, 1, &ctx, &len) == ACCESS_EXPAND_OK && !out[0] && len == 0);

    // Max event_id formatting.
    access_expand_context_t max_id = ctx;
    max_id.event.boot = max_id.event.sequence = UINT64_MAX;
    assert(access_expand_body("${event_id}", SKAC_ESCAPE_TEXT, out, sizeof(out), &max_id, &len) == ACCESS_EXPAND_OK);
    assert(!strcmp(out, "ffffffffffffffff-18446744073709551615") && len == ACCESS_EVENT_ID_MAX);

    // Method text mapping.
    assert(!strcmp(access_expand_method_text(SKAC_METHOD_PIN, false, false), "PIN"));
    assert(!strcmp(access_expand_method_text(SKAC_METHOD_NFC, false, false), "NFC"));
    assert(!strcmp(access_expand_method_text(SKAC_METHOD_FINGERPRINT, false, false), "Fingerprint"));
    assert(!strcmp(access_expand_method_text(SKAC_METHOD_NONE, true, false), "Lock"));
    assert(!strcmp(access_expand_method_text(SKAC_METHOD_NONE, false, true), "Manual test"));
    assert(!strcmp(access_expand_method_text(SKAC_METHOD_PIN, true, true), "Manual test"));
}

static void test_json_mode(void)
{
    const access_expand_context_t ctx = {
        .event = {.boot = 1, .sequence = 2},
        .credential = "Bob \"Admin\" \\ è 世界",
        .keypad = "Gate\t\"1\"\n",
        .method = "PIN",
        .wall_time_ms = INT64_C(1776000000007),
        .wall_time_available = true,
    };
    const char *tpl = "{\"credential\":\"${credential}\",\"keypad\":\"${keypad}\","
                      "\"method\":\"${method}\",\"ts\":\"${timestamp}\","
                      "\"lit\":\"\\${credential}\",\"esc\":\"line1\\n\\t\\\"ok\\\"\"}";
    assert(access_expand_validate_body(tpl, SKAC_ESCAPE_JSON, 2048) == ACCESS_EXPAND_OK);

    char out[512];
    assert(access_expand_body(tpl, SKAC_ESCAPE_JSON, out, sizeof(out), &ctx, NULL) == ACCESS_EXPAND_OK);
    cJSON *parsed = cJSON_Parse(out);
    assert(parsed);
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "credential")->valuestring, "Bob \"Admin\" \\ è 世界"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "keypad")->valuestring, "Gate\t\"1\"\n"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "method")->valuestring, "PIN"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "ts")->valuestring, "2026-04-12T13:20:00.007Z"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "lit")->valuestring, "${credential}"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "esc")->valuestring, "line1\n\t\"ok\""));
    cJSON_Delete(parsed);

    // Consecutive backslashes before variable in JSON string: 4 backslashes -> 2 in JSON -> 1 parsed.
    const char *path_tpl = "{\"path\":\"C:\\\\\\\\${credential}\"}";
    assert(access_expand_validate_body(path_tpl, SKAC_ESCAPE_JSON, 512) == ACCESS_EXPAND_OK);
    access_expand_context_t simple = ctx;
    simple.credential = "Alice";
    assert(access_expand_body(path_tpl, SKAC_ESCAPE_JSON, out, sizeof(out), &simple, NULL) == ACCESS_EXPAND_OK);
    parsed = cJSON_Parse(out);
    assert(parsed && !strcmp(cJSON_GetObjectItemCaseSensitive(parsed, "path")->valuestring, "C:\\Alice"));
    cJSON_Delete(parsed);

    // Invalid JSON templates rejected at validation time.
    static const char *const invalid_json[] = {
        "",
        "plain text",
        "{\"credential\":${credential}}",
        "{\"method\":${method}}",
        "{\"event\":${event_id}}",
        "{\"ts\":${timestamp}}",
        "{\"path\":\"C:\\\\${credential}\"}", // 2 backslashes before ${ -> 1 backslash -> invalid JSON \x
        "{\"a\":\"${credential}\"} trailing",
        "{\"a\":\"${credential}\"",
    };
    for (size_t i = 0; i < sizeof(invalid_json) / sizeof(invalid_json[0]); i++)
        assert(access_expand_validate_body(invalid_json[i], SKAC_ESCAPE_JSON, 2048) == ACCESS_EXPAND_INVALID_JSON);
    assert(access_expand_validate_body("{\"a\":\"${credential\"", SKAC_ESCAPE_JSON, 2048) == ACCESS_EXPAND_INVALID_SYNTAX);
    assert(access_expand_validate_body("{\"a\":\"${credential\"}", SKAC_ESCAPE_JSON, 2048) == ACCESS_EXPAND_UNKNOWN_VAR);

    // Worst-case JSON expansion overflow check:
    // credential worst-case JSON = 94, keypad worst-case JSON = 126.
    // 5 * 126 = 630 > 512 (MQTT expanded limit).
    assert(access_expand_validate_body("[\"${keypad}\",\"${keypad}\",\"${keypad}\",\"${keypad}\",\"${keypad}\"]",
                                       SKAC_ESCAPE_JSON, ACCESS_MQTT_EXPANDED_MAX) == ACCESS_EXPAND_OVERFLOW);
    // All 5 variables in one MQTT JSON payload fit comfortably within 512 bytes (worst-case 328 bytes).
    const char *all5 = "{\"id\":\"${event_id}\",\"c\":\"${credential}\",\"k\":\"${keypad}\",\"m\":\"${method}\",\"t\":\"${timestamp}\"}";
    assert(strlen(all5) <= 95);
    assert(access_expand_validate_body(all5, SKAC_ESCAPE_JSON, ACCESS_MQTT_EXPANDED_MAX) == ACCESS_EXPAND_OK);
}

static void test_http_headers(void)
{
    const access_expand_context_t ctx = {
        .event = {.boot = 0x10, .sequence = 9},
        .credential = "Alice è",
        .keypad = "Main Keypad",
        .method = "NFC",
        .wall_time_ms = INT64_C(1776000000999),
        .wall_time_available = true,
    };
    const char *hdrs =
        "Authorization: Bearer tok${notavar}\\${credential}\n"
        "X-Event: ${event_id}\n"
        "X-Cred: ${credential}\n"
        "X-Pad: ${keypad}\n"
        "X-Method: ${method}\n"
        "X-Time: ${timestamp}\n"
        "X-Lit: \\${credential} $$ $100";
    assert(access_expand_validate_headers(hdrs, 1024) == ACCESS_EXPAND_OK);

    char out[1024];
    size_t len = 0;
    assert(access_expand_headers(hdrs, out, sizeof(out), &ctx, &len) == ACCESS_EXPAND_OK);
    const char *expected =
        "Authorization: Bearer tok${notavar}\\${credential}\n"
        "X-Event: 0000000000000010-9\n"
        "X-Cred: Alice è\n"
        "X-Pad: Main Keypad\n"
        "X-Method: NFC\n"
        "X-Time: 2026-04-12T13:20:00.999Z\n"
        "X-Lit: ${credential} $$ $100";
    assert(!strcmp(out, expected) && len == strlen(expected));

    // Lowercase authorization is also strictly literal.
    assert(access_expand_validate_headers("authorization: Basic ${unknown}", 1024) == ACCESS_EXPAND_OK);

    // Header injection via runtime metadata is rejected.
    access_expand_context_t inject = ctx;
    inject.credential = "Alice\r\nHost: evil.example";
    assert(access_expand_headers("X-Cred: ${credential}", out, sizeof(out), &inject, NULL) ==
           ACCESS_EXPAND_INVALID_HEADER && !out[0]);
    inject.credential = "Alice\nX-Injected: 1";
    assert(access_expand_headers("X-Cred: ${credential}", out, sizeof(out), &inject, NULL) ==
           ACCESS_EXPAND_INVALID_HEADER && !out[0]);
    inject.credential = "Alice\x01";
    assert(access_expand_headers("X-Cred: ${credential}", out, sizeof(out), &inject, NULL) ==
           ACCESS_EXPAND_INVALID_HEADER && !out[0]);
    inject.credential = "Alice\x7f";
    assert(access_expand_headers("X-Cred: ${credential}", out, sizeof(out), &inject, NULL) ==
           ACCESS_EXPAND_INVALID_HEADER && !out[0]);

    // Header names cannot contain variable syntax or be forbidden headers.
    assert(access_expand_validate_headers("${method}: value", 1024) == ACCESS_EXPAND_INVALID_HEADER);
    assert(access_expand_validate_headers("Host: ${keypad}", 1024) == ACCESS_EXPAND_INVALID_HEADER);
    assert(access_expand_validate_headers("Content-Length: ${event_id}", 1024) == ACCESS_EXPAND_INVALID_HEADER);
    assert(access_expand_validate_headers("Transfer-Encoding: chunked", 1024) == ACCESS_EXPAND_INVALID_HEADER);
    assert(access_expand_validate_headers("Connection: keep-alive", 1024) == ACCESS_EXPAND_INVALID_HEADER);

    // Unknown variable in custom header rejected.
    assert(access_expand_validate_headers("X-Bad: ${action_id}", 1024) == ACCESS_EXPAND_UNKNOWN_VAR);
    assert(access_expand_validate_headers("X-Bad: ${", 1024) == ACCESS_EXPAND_INVALID_SYNTAX);

    // Worst-case expanded header overflow (> 1024 bytes) rejected.
    char many[512] = "X-Big: ";
    for (size_t i = 0; i < 17; i++) strcat(many, "${keypad}"); // 17 * 63 = 1071 > 1024
    assert(access_expand_validate_headers(many, 1024) == ACCESS_EXPAND_OVERFLOW);

    // Empty headers valid.
    assert(access_expand_validate_headers("", 1024) == ACCESS_EXPAND_OK);
    assert(access_expand_headers("", out, sizeof(out), &ctx, &len) == ACCESS_EXPAND_OK && !out[0] && len == 0);
}

int main(void)
{
    test_variables_and_escaping();
    test_json_mode();
    test_http_headers();
    puts("PASS access expand: 7 variables, backslash escaping, JSON mode, dynamic headers, injection checks and timestamps");
    return 0;
}
