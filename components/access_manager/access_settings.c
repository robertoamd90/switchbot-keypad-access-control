// SPDX-License-Identifier: GPL-3.0-only
#include "access_settings.h"
#include "access_expand.h"
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <ctype.h>

#ifdef ESP_PLATFORM
_Static_assert(sizeof(access_action_info_t) == 208u, "Keep the target action record within its storage budget");
#endif

static const cJSON *field(const cJSON *o, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(o, key);
}
static bool number(const cJSON *o, const char *key, uint32_t max, uint32_t *out)
{
    const cJSON *v = field(o, key);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble) || v->valuedouble < 0 ||
        v->valuedouble > max || floor(v->valuedouble) != v->valuedouble)
        return false;
    *out = (uint32_t)v->valuedouble;
    return true;
}
static bool gpio_selection(const cJSON *o, const char *key, int8_t *out)
{
    const cJSON *value = field(o, key);
    if (!cJSON_IsNumber(value) || !isfinite(value->valuedouble) ||
        value->valuedouble < -1 || value->valuedouble > 63 ||
        floor(value->valuedouble) != value->valuedouble)
        return false;
    *out = (int8_t)value->valuedouble;
    return true;
}
static bool text(const cJSON *o, const char *key, char *out, size_t size, bool required)
{
    const cJSON *v = field(o, key);
    if (!cJSON_IsString(v) || strlen(v->valuestring) >= size || (required && !v->valuestring[0]))
        return false;
    for (const unsigned char *p = (const unsigned char *)v->valuestring; *p; p++)
        if (*p < 32 || *p == 127)
            return false;
    snprintf(out, size, "%s", v->valuestring);
    return true;
}
// Phase B members are interpreted, never skipped: an object carrying a member
// this firmware does not know is refused instead of silently dropping it.
static bool only_keys(const cJSON *o, const char *const *keys, size_t count)
{
    const cJSON *item;
    cJSON_ArrayForEach(item, o) {
        size_t i = 0;
        while (i < count && (!item->string || strcmp(item->string, keys[i]))) ++i;
        if (i == count) return false;
    }
    return true;
}
static const char *const condition_names[] = {"ok", "ko", "always"};
static bool schedule_edit(skac_schedule_t *out, const cJSON *o)
{
    skac_schedule_t parsed, *schedule = &parsed; // the slot changes only when valid
    static const char *const keys[] = {"op", "revision", "slot", "name", "windows"},
                             *const window_keys[] = {"days", "start", "end"};
    const cJSON *windows = field(o, "windows");
    if (!only_keys(o, keys, 5) || !cJSON_IsArray(windows) || cJSON_GetArraySize(windows) < 1 ||
        cJSON_GetArraySize(windows) > (int)SKAC_SCHEDULE_WINDOWS)
        return false;
    memset(schedule, 0, sizeof(*schedule));
    if (!text(o, "name", schedule->name, sizeof(schedule->name), true)) return false;
    const cJSON *item;
    cJSON_ArrayForEach(item, windows) {
        uint32_t days, start, end;
        if (!cJSON_IsObject(item) || !only_keys(item, window_keys, 3) ||
            !number(item, "days", 0x7f, &days) || !number(item, "start", SKAC_MINUTES_PER_DAY - 1u, &start) ||
            !number(item, "end", SKAC_MINUTES_PER_DAY - 1u, &end))
            return false;
        schedule->windows[schedule->window_count++] =
            (skac_window_t){.days = (uint8_t)days, .start = (uint16_t)start, .end = (uint16_t)end};
    }
    *out = parsed;
    return true;
}
static bool http_lengths_valid(const uint16_t lengths[3])
{
    return lengths[0] <= ACCESS_HTTP_URL_MAX && lengths[1] <= ACCESS_HTTP_HEADERS_MAX &&
           lengths[2] <= ACCESS_HTTP_BODY_MAX &&
           (size_t)lengths[0] + lengths[1] + lengths[2] <= ACCESS_HTTP_CONTENT_MAX;
}

static size_t http_content_size(const uint16_t lengths[3])
{
    return (size_t)lengths[0] + lengths[1] + lengths[2];
}

static const char *authorization_line(const char *headers)
{
    static const char name[] = "Authorization:";
    for (const char *line = headers; *line;) {
        if (!strncasecmp(line, name, sizeof(name) - 1u))
            return line;
        const char *end = strchr(line, '\n');
        if (!end)
            break;
        line = end + 1;
    }
    return NULL;
}

static bool bearer_token_valid(const char *token, size_t length)
{
    if (!length)
        return false;
    for (size_t i = 0; i < length; i++) {
        const unsigned char byte = (unsigned char)token[i];
        if (byte <= ' ' || byte >= 127 || byte == ',')
            return false;
    }
    return true;
}

static const char *skip_header_space(const char *value, const char *end)
{
    while (value < end && (*value == ' ' || *value == '\t'))
        ++value;
    return value;
}

static bool begins_bearer(const char *value, const char *end)
{
    const size_t length = (size_t)(end - value);
    static const char scheme_punctuation[] = "!#$%&'*+-.^_`|~";
    return length >= 6u && !strncasecmp(value, "Bearer", 6) &&
           (length == 6u || (!isalnum((unsigned char)value[6]) &&
                            !strchr(scheme_punctuation, value[6])));
}

bool access_http_split_bearer(const char *headers, access_http_bearer_t *bearer)
{
    *bearer = (access_http_bearer_t){0};
    const char *line = authorization_line(headers);
    if (!line)
        return true;
    const char *newline = strchr(line, '\n');
    if (newline && authorization_line(newline + 1))
        return false;
    const char *end = newline ? newline : line + strlen(line);
    const char *value = skip_header_space(strchr(line, ':') + 1, end);
    if (!begins_bearer(value, end)) {
        // A combined legacy Authorization value can contain a Bearer token
        // alongside another scheme. Keep the entire value private in this case.
        for (const char *comma = memchr(value, ',', (size_t)(end - value)); comma;
             comma = memchr(comma + 1, ',', (size_t)(end - comma - 1)))
            if (begins_bearer(skip_header_space(comma + 1, end), end))
                return false;
        return true;
    }
    if (value + 6 == end || (value[6] != ' ' && value[6] != '\t'))
        return false;
    const char *token = skip_header_space(value + 6, end);
    const char *tail = end;
    while (tail > token && (tail[-1] == ' ' || tail[-1] == '\t'))
        --tail;
    if (!bearer_token_valid(token, (size_t)(tail - token)))
        return false;
    bearer->line = line;
    bearer->length = (size_t)(end - line);
    return true;
}

bool access_http_storage_init(access_action_info_t *info, const uint16_t lengths[3])
{
    if (!http_lengths_valid(lengths))
        return false;
    const size_t content = http_content_size(lengths);
    if (content <= ACCESS_HTTP_INLINE_MAX) {
        memset(info->http.data, 0, sizeof(info->http.data));
        info->http.is_external = false;
        return true;
    }
    access_http_data_t *data = malloc(sizeof(*data) + content + 3u);
    if (!data)
        return false;
    data->refs = 1;
    memcpy(data->lengths, lengths, sizeof(data->lengths));
    info->http.external = data;
    info->http.is_external = true;
    return true;
}

char *access_http_storage(access_action_info_t *info)
{
    return info->http.is_external ? info->http.external->strings : info->http.data;
}

void access_http_data_retain(access_http_data_t *data)
{
    if (data)
        (void)__atomic_add_fetch(&data->refs, 1, __ATOMIC_RELAXED);
}

void access_http_data_release(access_http_data_t *data)
{
    if (data && __atomic_sub_fetch(&data->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(data);
}

void access_http_retain(const access_action_info_t *info)
{
    if (info->http.is_external)
        access_http_data_retain(info->http.external);
}

void access_http_release(access_action_info_t *info)
{
    if (info->http.is_external)
        access_http_data_release(info->http.external);
    memset(&info->http, 0, sizeof(info->http));
}

static bool http_content_valid(const char *url, const char *headers, const char *body)
{
    if (strncmp(url,"http://",7) && strncmp(url,"https://",8)) return false;
    const char *host=url+(url[4]=='s'?8:7);
    const size_t authority_size=strcspn(host,"/?#");
    if (!authority_size || *host==':' || memchr(host,'@',authority_size) || strchr(host,'#')) return false;
    for (const unsigned char *p=(const unsigned char *)url;*p;p++)
        if (*p<=32 || *p==127) return false;
    const char *line=headers;
    while(*line) {
        const char *end=strchr(line,'\n');
        size_t length=end?(size_t)(end-line):strlen(line);
        const char *colon=memchr(line,':',length);
        if(!colon || colon==line)return false;
        size_t name_length=(size_t)(colon-line);
        for(size_t i=0;i<name_length;i++)
            if(!(isalnum((unsigned char)line[i]) || strchr("!#$%&'*+-.^_`|~",line[i])))return false;
        static const char *const forbidden[]={"host","content-length","transfer-encoding","connection"};
        for(size_t i=0;i<sizeof(forbidden)/sizeof(forbidden[0]);i++)
            if(name_length==strlen(forbidden[i])) {
                bool equal=true;
                for(size_t j=0;j<name_length;j++)
                    if(tolower((unsigned char)line[j])!=forbidden[i][j])equal=false;
                if(equal)return false;
            }
        for(const unsigned char *p=(const unsigned char *)colon+1;p<(const unsigned char *)line+length;p++)
            if((*p<32 && *p!='\t') || *p==127)return false;
        if(!end)break;
        line=end+1;
    }
    for (const unsigned char *p=(const unsigned char *)body;*p;p++)
        if ((*p<32 && *p!='\n' && *p!='\r' && *p!='\t') || *p==127) return false;
    return true;
}

static skac_result_t pack_http(access_action_info_t *info, access_http_method_t method,
                               uint16_t timeout_ms, const char *url, const char *headers,
                               const char *body, const char **error)
{
    if (!info || method < ACCESS_HTTP_GET || method > ACCESS_HTTP_DELETE ||
        timeout_ms < 100 || timeout_ms > 10000 || !url || !headers || !body)
        return SKAC_INVALID;
    const size_t sizes[] = {strlen(url), strlen(headers), strlen(body)};
    if (sizes[0] > ACCESS_HTTP_URL_MAX) {
        *error = "HTTP URL exceeds 1024 UTF-8 bytes.";
        return SKAC_INVALID;
    }
    if (sizes[1] > ACCESS_HTTP_HEADERS_MAX) {
        *error = "HTTP headers exceed 1024 UTF-8 bytes.";
        return SKAC_INVALID;
    }
    if (sizes[2] > ACCESS_HTTP_BODY_MAX) {
        *error = "HTTP body exceeds 2048 UTF-8 bytes.";
        return SKAC_INVALID;
    }
    if (sizes[0] + sizes[1] + sizes[2] > ACCESS_HTTP_CONTENT_MAX) {
        *error = "HTTP URL, headers and body exceed the combined budget of 3072 UTF-8 bytes.";
        return SKAC_INVALID;
    }
    if (!http_content_valid(url, headers, body)) {
        *error = "Enter a valid HTTP(S) URL, header lines and text body.";
        return SKAC_INVALID;
    }
    const uint16_t lengths[] = {(uint16_t)sizes[0], (uint16_t)sizes[1], (uint16_t)sizes[2]};
    if (!access_http_storage_init(info, lengths)) {
        *error = "Not enough memory to save this HTTP request. Close other clients and retry.";
        return SKAC_CAPACITY;
    }
    info->http.method = (uint8_t)method;
    info->http.timeout_ms = timeout_ms;
    char *data = access_http_storage(info);
    memcpy(data, url, sizes[0] + 1u);
    memcpy(data + sizes[0] + 1u, headers, sizes[1] + 1u);
    memcpy(data + sizes[0] + sizes[1] + 2u, body, sizes[2] + 1u);
    return SKAC_OK;
}

static skac_result_t pack_http_edit(access_action_info_t *info, access_http_method_t method,
                                  uint16_t timeout, const char *url, const char *headers,
                                  const char *body, const access_action_info_t *saved,
                                  const cJSON *mode, const cJSON *token, const char **error)
{
    const bool bearer_mode = mode && !strcmp(mode->valuestring, "bearer");
    const char *new_token = token ? token->valuestring : "";
    const char *saved_headers;
    access_http_unpack(saved, NULL, &saved_headers, NULL);
    access_http_bearer_t existing;
    if (!access_http_split_bearer(saved_headers, &existing)) {
        if (!mode && !strcmp(headers, saved_headers))
            return pack_http(info, method, timeout, url, headers, body, error);
        *error = "The saved request has ambiguous Authorization headers. Review or replace it explicitly before editing its private details.";
        return SKAC_INVALID;
    }

    const bool custom_auth = authorization_line(headers) != NULL;
    if (bearer_mode && custom_auth) {
        *error = "Remove the custom Authorization header before selecting Bearer Token.";
        return SKAC_CONFLICT;
    }
    if (mode && !bearer_mode && custom_auth) {
        access_http_bearer_t supplied;
        if (!access_http_split_bearer(headers, &supplied)) {
            *error = "Enter a single unambiguous custom Authorization header.";
            return SKAC_CONFLICT;
        }
    }
    // Older clients can send literal Authorization headers. For a replacement
    // with no Authorization field, retain a saved Bearer line by default.
    if (!bearer_mode && (mode || custom_auth || !existing.line))
        return pack_http(info, method, timeout, url, headers, body, error);

    static const char prefix[] = "Authorization: Bearer ";
    const size_t token_length = strlen(new_token);
    if (token_length && !bearer_token_valid(new_token, token_length)) {
        *error = "Enter a single ASCII Bearer token without whitespace or commas.";
        return SKAC_INVALID;
    }
    if (!token_length && !existing.line) {
        *error = "Enter a Bearer token.";
        return SKAC_INVALID;
    }
    const size_t custom_length = strlen(headers);
    if (!token_length && bearer_mode) {
        // An ordinary edit can preserve the original spacing and position of
        // the saved Authorization line when the other headers still match.
        const char *suffix = existing.line + existing.length;
        if (*suffix == '\n')
            ++suffix;
        size_t before = (size_t)(existing.line - saved_headers);
        if (!*suffix && before)
            --before;
        const size_t after = strlen(suffix);
        if (custom_length == before + after && !memcmp(headers, saved_headers, before) &&
            !memcmp(headers + before, suffix, after))
            return pack_http(info, method, timeout, url, saved_headers, body, error);
    }
    const size_t line_length = token_length ? sizeof(prefix) - 1u + token_length : existing.length;
    const bool separator = custom_length && headers[custom_length - 1u] != '\n';
    const size_t merged_length = custom_length + separator + line_length;
    if (merged_length > ACCESS_HTTP_HEADERS_MAX) {
        *error = "Custom headers and Bearer authentication exceed the 1024-byte headers limit.";
        return SKAC_INVALID;
    }
    char *merged = malloc(merged_length + 1u);
    if (!merged) {
        *error = "Not enough memory to save this HTTP request. Close other clients and retry.";
        return SKAC_CAPACITY;
    }
    memcpy(merged, headers, custom_length);
    if (separator)
        merged[custom_length] = '\n';
    char *line = merged + custom_length + separator;
    if (token_length) {
        memcpy(line, prefix, sizeof(prefix) - 1u);
        memcpy(line + sizeof(prefix) - 1u, new_token, token_length);
    } else {
        memcpy(line, existing.line, existing.length);
    }
    merged[merged_length] = '\0';
    const skac_result_t result = pack_http(info, method, timeout, url, merged, body, error);
    free(merged);
    return result;
}

bool access_http_pack(access_action_info_t *info, access_http_method_t method, uint16_t timeout_ms,
                      const char *url, const char *headers, const char *body)
{
    const char *error;
    return pack_http(info, method, timeout_ms, url, headers, body, &error) == SKAC_OK;
}

static bool http_strings(const access_action_info_t *info, const char *strings[3])
{
    const char *cursor = info->http.data;
    const char *end = cursor + sizeof(info->http.data);
    if (info->http.is_external) {
        const access_http_data_t *data = info->http.external;
        if (!data || !http_lengths_valid(data->lengths) ||
            http_content_size(data->lengths) <= ACCESS_HTTP_INLINE_MAX)
            return false;
        cursor = data->strings;
        for (size_t i = 0; i < 3; i++) {
            strings[i] = cursor;
            const size_t length = data->lengths[i];
            if (cursor[length] || memchr(cursor, 0, length))
                return false;
            cursor += length + 1u;
        }
        return true;
    }
    for (size_t i = 0; i < 3; i++) {
        const char *separator = memchr(cursor, 0, (size_t)(end - cursor));
        if (!separator)
            return false;
        strings[i] = cursor;
        cursor = separator + 1;
    }
    for (; cursor < end; cursor++)
        if (*cursor)
            return false;
    return true;
}

void access_http_unpack(const access_action_info_t *info, const char **url,
                        const char **headers, const char **body)
{
    const char *strings[3];
    const bool valid = info && http_strings(info, strings);
    if (url) *url = valid ? strings[0] : "";
    if (headers) *headers = valid ? strings[1] : "";
    if (body) *body = valid ? strings[2] : "";
}

bool access_http_storage_valid(const access_action_info_t *info)
{
    const char *strings[3];
    if (!access_http_method(info) || info->http.timeout_ms < 100 ||
        info->http.timeout_ms > 10000 || !http_strings(info, strings))
        return false;
    return strings[0][0] ? http_content_valid(strings[0], strings[1], strings[2]) :
        !strings[1][0] && !strings[2][0];
}

const char *access_http_method(const access_action_info_t *info)
{
    static const char *const methods[]={"","GET","POST","PUT","PATCH","DELETE"};
    return info && info->http.method>=ACCESS_HTTP_GET &&
        info->http.method<=ACCESS_HTTP_DELETE?methods[info->http.method]:NULL;
}
static bool access_action_template_check(const skac_action_t *action,
                                         const access_action_info_t *info,
                                         const char **error)
{
    if (!action || !info || action->disabled)
        return true;
    if (action->kind == SKAC_ACTION_HTTP) {
        const char *headers = NULL, *body = NULL;
        access_http_unpack(info, NULL, &headers, &body);
        const access_expand_status_t hst =
            access_expand_validate_headers(headers, ACCESS_HTTP_HEADERS_MAX);
        if (hst != ACCESS_EXPAND_OK) {
            if (error) {
                *error = hst == ACCESS_EXPAND_OVERFLOW
                    ? "Expanded HTTP headers can exceed 1024 bytes."
                    : hst == ACCESS_EXPAND_INVALID_HEADER
                    ? "Invalid HTTP header format or forbidden header."
                    : "HTTP custom header values use an unknown or malformed ${...} variable. "
                      "Supported variables: ${event_id}, ${credential}, ${keypad}, ${method}, ${timestamp}. "
                      "Escape literal expressions with \\${...}.";
            }
            return false;
        }
        const access_expand_status_t bst = access_expand_validate_body(
            body, (skac_escape_mode_t)action->escape_mode, ACCESS_HTTP_BODY_MAX);
        if (bst != ACCESS_EXPAND_OK) {
            if (error) {
                *error = bst == ACCESS_EXPAND_OVERFLOW
                    ? "Expanded HTTP body can exceed 2048 bytes."
                    : bst == ACCESS_EXPAND_INVALID_JSON
                    ? "HTTP body is not valid JSON in JSON escape mode."
                    : "HTTP body uses an unknown or malformed ${...} variable. "
                      "Supported variables: ${event_id}, ${credential}, ${keypad}, ${method}, ${timestamp}. "
                      "Escape literal expressions with \\${...}.";
            }
            return false;
        }
        return true;
    }
    if (action->kind == SKAC_ACTION_MQTT) {
        const access_expand_status_t mst = access_expand_validate_body(
            info->payload, (skac_escape_mode_t)action->escape_mode, ACCESS_MQTT_EXPANDED_MAX);
        if (mst != ACCESS_EXPAND_OK) {
            if (error) {
                *error = mst == ACCESS_EXPAND_OVERFLOW
                    ? "Expanded MQTT payload can exceed 512 bytes."
                    : mst == ACCESS_EXPAND_INVALID_JSON
                    ? "MQTT payload is not valid JSON in JSON escape mode."
                    : "MQTT payload uses an unknown or malformed ${...} variable. "
                      "Supported variables: ${event_id}, ${credential}, ${keypad}, ${method}, ${timestamp}. "
                      "Escape literal expressions with \\${...}.";
            }
            return false;
        }
        return true;
    }
    return true;
}
bool access_action_template_valid(const skac_action_t *action, const access_action_info_t *info)
{
    return access_action_template_check(action, info, NULL);
}
size_t access_settings_invalid_template(const access_settings_t *s)
{
    for (size_t i = 0; s && i < s->core.policy.action_count; i++)
        if (!access_action_template_valid(&s->core.policy.actions[i], &s->actions[i]))
            return i;
    return SKAC_MAX_ACTIONS;
}
bool access_device_id(const char *s, uint64_t *out)
{
    if (!s || strlen(s) != 17 || !out)
        return false;
    uint64_t value = 0;
    for (size_t i = 0; i < 17; i++) {
        if (i % 3 == 2) {
            if (s[i] != ':')
                return false;
            continue;
        }
        const char c = s[i];
        unsigned n;
        if (c >= '0' && c <= '9')
            n = (unsigned)(c - '0');
        else if (c >= 'A' && c <= 'F')
            n = (unsigned)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f')
            n = (unsigned)(c - 'a' + 10);
        else
            return false;
        value = (value << 4) | n;
    }
    if (!value)
        return false;
    *out = value;
    return true;
}
void access_device_text(uint64_t id, char out[18])
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)((id >> 40) & 255),
             (unsigned)((id >> 32) & 255), (unsigned)((id >> 24) & 255),
             (unsigned)((id >> 16) & 255), (unsigned)((id >> 8) & 255), (unsigned)(id & 255));
}
void access_settings_init(access_settings_t *s, skac_target_t target)
{
    memset(s, 0, sizeof(*s));
    s->revision = 1;
    skac_config_defaults(target, &s->hardware);
    s->hardware.generation = 1;
    s->core.policy.hardware_generation = 1;
}
void access_settings_clone(access_settings_t *dest, const access_settings_t *source)
{
    *dest = *source;
    for (size_t i = 0; i < dest->core.policy.action_count; i++)
        if (dest->core.policy.actions[i].kind == SKAC_ACTION_HTTP)
            access_http_retain(&dest->actions[i]);
}

void access_settings_release(access_settings_t *settings)
{
    if (!settings)
        return;
    for (size_t i = 0; i < settings->core.policy.action_count && i < SKAC_MAX_ACTIONS; i++)
        if (settings->core.policy.actions[i].kind == SKAC_ACTION_HTTP)
            access_http_release(&settings->actions[i]);
    memset(settings, 0, sizeof(*settings));
}

void access_settings_move(access_settings_t *dest, access_settings_t *source)
{
    if (dest == source)
        return;
    access_settings_release(dest);
    *dest = *source;
    memset(source, 0, sizeof(*source));
}

void access_settings_redact_http(access_settings_t *settings)
{
    for (size_t i = 0; i < settings->core.policy.action_count; i++) {
        skac_action_t *action = &settings->core.policy.actions[i];
        if (action->kind != SKAC_ACTION_HTTP)
            continue;
        access_action_info_t *info = &settings->actions[i];
        const uint8_t method = info->http.method;
        const uint16_t timeout = info->http.timeout_ms;
        access_http_release(info);
        info->http.method = method;
        info->http.timeout_ms = timeout;
        action->disabled = true;
    }
}

static const access_device_t *device(const access_settings_t *s, uint64_t id, uint32_t gen)
{
    for (size_t i = 0; i < s->device_count; i++)
        if (s->devices[i].id == id && s->devices[i].generation == gen)
            return &s->devices[i];
    return NULL;
}
static bool gpio_mask(const cJSON *array, uint64_t *mask)
{
    if (!cJSON_IsArray(array) || cJSON_GetArraySize(array)>64) return false;
    *mask=0;
    const cJSON *pin;
    cJSON_ArrayForEach(pin,array) {
        if (!cJSON_IsNumber(pin) || !isfinite(pin->valuedouble) ||
            pin->valuedouble<0 || pin->valuedouble>63 || floor(pin->valuedouble)!=pin->valuedouble)
            return false;
        const uint64_t bit=UINT64_C(1)<<(unsigned)pin->valuedouble;
        if (*mask&bit) return false;
        *mask|=bit;
    }
    return true;
}
static bool role_read(const cJSON *o, const char *name, int8_t *gpio, bool *active_low)
{
    const cJSON *role=field(o,name);
    *gpio=SKAC_GPIO_UNUSED;*active_low=false;
    if(!role || cJSON_IsNull(role))return true;
    uint32_t pin;
    if(!cJSON_IsObject(role) || cJSON_GetArraySize(role)!=2 ||
       !number(role,"gpio",63,&pin) || !cJSON_IsBool(field(role,"active_low")))return false;
    *gpio=(int8_t)pin;*active_low=cJSON_IsTrue(field(role,"active_low"));return true;
}
static bool board_roles(const cJSON *o, skac_config_t *hardware)
{
    return role_read(o,"led",&hardware->led_gpio,&hardware->led_active_low) &&
        role_read(o,"button",&hardware->button_gpio,&hardware->button_active_low);
}
static bool output_list_read(const cJSON *list, skac_config_t *hardware)
{
    if(!cJSON_IsArray(list) || cJSON_GetArraySize(list)>(int)SKAC_MAX_OUTPUTS)return false;
    hardware->output_count=0;
    const cJSON *entry;
    cJSON_ArrayForEach(entry,list) {
        const cJSON *enabled=field(entry,"enabled"),*polarity=field(entry,"active_low");
        uint32_t gpio;
        skac_output_t *output=&hardware->outputs[hardware->output_count];
        if(!cJSON_IsObject(entry) || !number(entry,"gpio",63,&gpio) ||
           !text(entry,"name",output->name,sizeof(output->name),true) ||
           strlen(output->name)>31 || !cJSON_IsBool(polarity) ||
           (enabled && !cJSON_IsBool(enabled)))return false;
        const cJSON *member;
        cJSON_ArrayForEach(member,entry) {
            const char *key=member->string;
            if(!key || (strcmp(key,"name") && strcmp(key,"gpio") &&
               strcmp(key,"active_low") && strcmp(key,"enabled")))return false;
        }
        output->gpio=(int8_t)gpio;
        output->active_low=cJSON_IsTrue(polarity);
        output->disabled=enabled && !cJSON_IsTrue(enabled);
        for(size_t i=0;i<hardware->output_count;i++)
            if(!strcmp(hardware->outputs[i].name,output->name))return false;
        ++hardware->output_count;
    }
    return true;
}
static bool output_list_export(cJSON *board,const skac_config_t *hardware)
{
    cJSON *outputs=cJSON_AddArrayToObject(board,"outputs");
    if(!outputs)return false;
    for(size_t i=0;i<hardware->output_count;i++) {
        const skac_output_t *v=&hardware->outputs[i];
        cJSON *entry=cJSON_CreateObject();
        if(!entry || !cJSON_AddItemToArray(outputs,entry) ||
           !cJSON_AddStringToObject(entry,"name",v->name) ||
           !cJSON_AddNumberToObject(entry,"gpio",v->gpio) ||
           !cJSON_AddBoolToObject(entry,"active_low",v->active_low) ||
           !cJSON_AddBoolToObject(entry,"enabled",!v->disabled))return false;
    }
    return true;
}
static bool role_export(cJSON *o,const char *name,int pin,bool active_low)
{
    if(pin==SKAC_GPIO_UNUSED)return cJSON_AddNullToObject(o,name)!=NULL;
    cJSON *role=cJSON_AddObjectToObject(o,name);
    return role && cJSON_AddNumberToObject(role,"gpio",pin) && cJSON_AddBoolToObject(role,"active_low",active_low);
}
static bool board_read(const cJSON *o, skac_target_t target, access_board_t *board)
{
    uint32_t schema;
    const cJSON *chip=field(o,"target");
    const char *expected=skac_target_name(target);
    memset(board,0,sizeof(*board));
    const cJSON *member;
    cJSON_ArrayForEach(member,o) {
        const char *key=member->string;
        if (!key || (strcmp(key,"schema") && strcmp(key,"target") && strcmp(key,"name") &&
            strcmp(key,"gpio") && strcmp(key,"reserved_gpio") && strcmp(key,"led") && strcmp(key,"button") && strcmp(key,"outputs") && strcmp(key,"op") && strcmp(key,"revision")))return false;
    }
    if (!expected || !number(o,"schema",4,&schema) || schema<2 || !cJSON_IsString(chip) ||
        strcmp(chip->valuestring,expected) || !text(o,"name",board->name,sizeof(board->name),true) ||
        !gpio_mask(field(o,"gpio"),&board->gpio) ||
        !gpio_mask(field(o,"reserved_gpio"),&board->reserved_gpio) ||
        (schema==3 && !cJSON_IsArray(field(o,"outputs"))) ||
        (schema!=3 && field(o,"outputs")) || field(o,"actions")) return false;
    board->configured=true;
    return true;
}
cJSON *access_board_export(const access_settings_t *s)
{
    if (!s->board.configured) return cJSON_CreateNull();
    cJSON *o=cJSON_CreateObject();
    if (!o) return NULL;
    if (!cJSON_AddNumberToObject(o,"schema",4) ||
        !cJSON_AddStringToObject(o,"target",skac_target_name(s->hardware.target)) ||
        !cJSON_AddStringToObject(o,"name",s->board.name)) goto failed;
    cJSON *pins=cJSON_AddArrayToObject(o,"gpio"),*reserved=cJSON_AddArrayToObject(o,"reserved_gpio");
    if (!pins || !reserved) goto failed;
    for (unsigned i=0;i<64;i++) {
        if ((s->board.gpio&(UINT64_C(1)<<i)) && !cJSON_AddItemToArray(pins,cJSON_CreateNumber(i)))goto failed;
        if ((s->board.reserved_gpio&(UINT64_C(1)<<i)) && !cJSON_AddItemToArray(reserved,cJSON_CreateNumber(i)))goto failed;
    }
    if(!role_export(o,"led",s->hardware.led_gpio,s->hardware.led_active_low) ||
       !role_export(o,"button",s->hardware.button_gpio,s->hardware.button_active_low))goto failed;
    return o;
failed:
    cJSON_Delete(o);return NULL;
}
skac_result_t access_settings_validate(const access_settings_t *s)
{
    if (!s || !s->revision || s->device_count > SKAC_MAX_KEYPADS ||
        skac_config_validate(&s->hardware) != SKAC_OK ||
        s->core.policy.hardware_generation != s->hardware.generation ||
        s->core.policy.output_count != s->hardware.output_count)
        return SKAC_INVALID;
    if ((s->board.configured && !skac_label_valid(s->board.name,sizeof(s->board.name))) ||
        (!s->board.configured && (s->board.gpio || s->board.reserved_gpio || s->hardware.output_count)))
        return SKAC_INVALID;
    const int system_pins[] = {s->hardware.led_gpio, s->hardware.button_gpio};
    for (size_t i = 0; i < 2; ++i) {
        const int pin = system_pins[i];
        if (pin == SKAC_GPIO_UNUSED)
            continue;
        if (!s->board.configured || !(s->board.gpio & (UINT64_C(1) << (unsigned)pin)) ||
            (s->board.reserved_gpio & (UINT64_C(1) << (unsigned)pin)))
            return SKAC_CONFLICT;
    }
    for (size_t i=0;i<s->hardware.output_count;i++) {
        const uint64_t bit=UINT64_C(1)<<(unsigned)s->hardware.outputs[i].gpio;
        if (!(s->board.gpio&bit) || (s->board.reserved_gpio&bit))return SKAC_CONFLICT;
    }
    for (size_t i = 0; i < s->device_count; i++) {
        if (!s->devices[i].id || !s->devices[i].generation ||
            !memchr(s->devices[i].lock_name, 0, ACCESS_LABEL_SIZE) ||
            (s->devices[i].lock_name[0] &&
             !skac_label_valid(s->devices[i].lock_name, ACCESS_LABEL_SIZE)))
            return SKAC_INVALID;
        for (size_t j = 0; j < i; j++)
            if (s->devices[j].id == s->devices[i].id)
                return SKAC_CONFLICT;
    }
    for (size_t i = 0; i < s->core.policy.credential_count; i++)
        if (s->core.policy.credentials[i].id >= UINT32_C(0x80000000) ||
            s->core.policy.credentials[i].key.pairing_generation > UINT32_MAX ||
            !device(s, s->core.policy.credentials[i].key.keypad,
                    (uint32_t)s->core.policy.credentials[i].key.pairing_generation))
            return SKAC_CONFLICT;
    for (size_t i = 0; i < s->core.policy.action_count; i++) {
        const access_action_info_t *a = &s->actions[i];
        if (s->core.policy.actions[i].kind == SKAC_ACTION_MQTT &&
            s->core.policy.actions[i].mqtt_reference != i + 1u)
            return SKAC_INVALID;
        if(s->core.policy.actions[i].kind==SKAC_ACTION_HTTP &&
           s->core.policy.actions[i].http_reference!=i+1u)return SKAC_INVALID;
        const skac_action_t *action=&s->core.policy.actions[i];
        if (!skac_label_valid(a->name, sizeof(a->name)))
            return SKAC_INVALID;
        if (action->kind==SKAC_ACTION_MQTT &&
            (!memchr(a->topic,0,sizeof(a->topic)) || !memchr(a->payload,0,sizeof(a->payload))))
            return SKAC_INVALID;
        if (action->kind == SKAC_ACTION_HTTP) {
            if (!access_http_storage_valid(a))
                return SKAC_INVALID;
            const char *url;
            access_http_unpack(a, &url, NULL, NULL);
            if (!*url && !action->disabled)
                return SKAC_INVALID;
        }
        if ((action->kind == SKAC_ACTION_MQTT || action->kind == SKAC_ACTION_HTTP) &&
            action->escape_mode > SKAC_ESCAPE_JSON)
            return SKAC_INVALID;
        if (action->kind == SKAC_ACTION_MQTT &&
            (!a->topic[0] || strchr(a->topic, '#') || strchr(a->topic, '+')))
            return SKAC_INVALID;
    }
    for (size_t i = 0; i < s->core.policy.rule_count; i++) {
        const skac_rule_t *rule = &s->core.policy.rules[i];
        if (rule->event_kind == SKAC_EVENT_CREDENTIAL) {
            if (rule->id != rule->credential_id)
                return SKAC_INVALID;
        } else if (rule->event_kind == SKAC_EVENT_LOCK) {
            if (rule->pairing_generation > UINT32_MAX)
                return SKAC_CONFLICT;
            size_t device_index = 0;
            while (device_index < s->device_count &&
                   (s->devices[device_index].id != rule->keypad ||
                    s->devices[device_index].generation != rule->pairing_generation))
                ++device_index;
            if (device_index == s->device_count)
                return SKAC_CONFLICT;
            if (rule->id != UINT32_C(0x80000000) + (uint32_t)device_index)
                return SKAC_INVALID;
        }
    }
    return skac_access_policy_validate(&s->core.policy);
}
static const char *kind_text(skac_action_kind_t kind)
{
    return kind == SKAC_ACTION_PULSE          ? "pulse"
           : kind == SKAC_ACTION_SET_ACTIVE   ? "on"
           : kind == SKAC_ACTION_SET_INACTIVE ? "off"
           : kind == SKAC_ACTION_TOGGLE       ? "toggle"
           : kind == SKAC_ACTION_HTTP         ? "http"
                                              : "mqtt";
}
static const char *method_text(skac_method_t method)
{
    return method == SKAC_METHOD_PIN           ? "PIN"
           : method == SKAC_METHOD_NFC         ? "NFC"
           : method == SKAC_METHOD_FINGERPRINT ? "Fingerprint"
                                               : "Lock";
}
static void remove_rule(access_settings_t *s, uint32_t id)
{
    for (size_t i = 0; i < s->core.policy.rule_count; i++)
        if (s->core.policy.rules[i].id == id) {
            memmove(&s->core.policy.rules[i], &s->core.policy.rules[i + 1],
                    (s->core.policy.rule_count - i - 1) * sizeof(skac_rule_t));
            memset(&s->core.policy.rules[--s->core.policy.rule_count], 0, sizeof(skac_rule_t));
            break;
        }
}
skac_result_t access_settings_bind_keypad(access_settings_t *s, uint64_t id, uint32_t generation)
{
    if (!s || !id || !generation || !s->core.boot_id || s->core.revision != s->revision)
        return SKAC_INVALID;
    size_t slot = 0;
    while (slot < s->device_count && s->devices[slot].id != id)
        ++slot;
    if (slot < s->device_count && s->devices[slot].generation == generation)
        return SKAC_OK;
    if (slot >= SKAC_MAX_KEYPADS || s->revision >= UINT32_MAX - 1)
        return SKAC_CAPACITY;
    skac_result_t result = skac_access_bind_keypad(&s->core, id, generation, s->revision);
    if (result != SKAC_OK)
        return result;
    if (slot == s->device_count)
        ++s->device_count;
    s->devices[slot] = (access_device_t){.id = id, .generation = generation};
    s->revision = (uint32_t)s->core.revision;
    return SKAC_OK;
}

skac_result_t access_settings_forget(access_settings_t *s, uint64_t keypad)
{
    if (!s || !keypad || s->revision >= UINT32_MAX - 1)
        return SKAC_INVALID;
    // Rules must be removed before their referenced credentials are compacted.
    for (size_t i = 0; i < s->core.policy.rule_count;) {
        const skac_rule_t *rule = &s->core.policy.rules[i];
        bool affected = rule->event_kind == SKAC_EVENT_LOCK && rule->keypad == keypad;
        for (size_t j = 0; j < s->core.policy.credential_count; j++)
            if (s->core.policy.credentials[j].id == rule->credential_id &&
                s->core.policy.credentials[j].key.keypad == keypad)
                affected = true;
        if (affected) remove_rule(s, rule->id); else ++i;
    }
    for (size_t i = 0; i < s->core.policy.credential_count;)
        if (s->core.policy.credentials[i].key.keypad == keypad) {
            memmove(&s->core.policy.credentials[i], &s->core.policy.credentials[i + 1],
                    (s->core.policy.credential_count - i - 1) * sizeof(skac_credential_t));
            memset(&s->core.policy.credentials[--s->core.policy.credential_count], 0,
                   sizeof(skac_credential_t));
        } else ++i;
    for (size_t i = 0; i < s->device_count; i++)
        if (s->devices[i].id == keypad) {
            memmove(&s->devices[i], &s->devices[i + 1],
                    (s->device_count - i - 1) * sizeof(access_device_t));
            memset(&s->devices[--s->device_count], 0, sizeof(access_device_t));
            break;
        }
    // Lock rule IDs are encoded by device slot. Preserve the remaining
    // keypads' mappings when compacting the device table.
    for (size_t i = 0; i < s->core.policy.rule_count; i++) {
        skac_rule_t *rule = &s->core.policy.rules[i];
        if (rule->event_kind == SKAC_EVENT_LOCK)
            for (size_t j = 0; j < s->device_count; j++)
                if (s->devices[j].id == rule->keypad)
                    rule->id = UINT32_C(0x80000000) + (uint32_t)j;
    }
    const skac_result_t result = access_settings_validate(s);
    if (result == SKAC_OK) ++s->revision;
    return result;
}
static void invalidate_gpio_assignments(access_settings_t *s, int output_index)
{
    for (size_t i = 0; i < s->core.policy.rule_count; i++) {
        skac_rule_t *rule = &s->core.policy.rules[i];
        bool affected = false;
        for (size_t j = 0; j < rule->action_count; j++)
            for (size_t k = 0; k < s->core.policy.action_count; k++) {
                const skac_action_t *action = &s->core.policy.actions[k];
                if (action->id == rule->action_ids[j] && action->kind != SKAC_ACTION_MQTT && action->kind != SKAC_ACTION_HTTP &&
                    (output_index < 0 || action->output_index == output_index))
                    affected = true;
            }
        if (affected) {
            rule->enabled = false;
            for (size_t j = 0; j < s->core.policy.credential_count; j++)
                if (s->core.policy.credentials[j].id == rule->credential_id)
                    s->core.policy.credentials[j].enabled = false;
        }
    }
}
void access_settings_revalidate_wiring(access_settings_t *candidate,const skac_config_t *previous)
{
    if(!candidate || !previous)return;
    bool matched[SKAC_MAX_OUTPUTS]={0};
    int8_t old_for_new[SKAC_MAX_OUTPUTS];
    for(size_t i=0;i<candidate->hardware.output_count;i++)old_for_new[i]=-1;
    // Preserve identity across reorder first. Only then interpret a name change
    // on an unchanged GPIO as a rename of that same physical output.
    for(size_t i=0;i<candidate->hardware.output_count;i++)
        for(size_t j=0;j<previous->output_count;j++)
            if(!matched[j] && !strcmp(candidate->hardware.outputs[i].name,previous->outputs[j].name)) {
                old_for_new[i]=(int8_t)j;matched[j]=true;break;
            }
    for(size_t i=0;i<candidate->hardware.output_count;i++)if(old_for_new[i]<0)
        for(size_t j=0;j<previous->output_count;j++)
            if(!matched[j] && candidate->hardware.outputs[i].gpio==previous->outputs[j].gpio) {
                old_for_new[i]=(int8_t)j;matched[j]=true;break;
            }
    for(size_t i=0;i<candidate->hardware.output_count;i++) {
        const skac_output_t *fresh=&candidate->hardware.outputs[i];
        const int old_index=old_for_new[i];
        if(old_index<0)invalidate_gpio_assignments(candidate,(int)i);
        else {
            const skac_output_t *old=&previous->outputs[(size_t)old_index];
            if(old->gpio!=fresh->gpio || old->active_low!=fresh->active_low || old->disabled!=fresh->disabled)
                invalidate_gpio_assignments(candidate,(int)i);
        }
    }
}
static int output_by_name(const skac_config_t *hardware,const char *name)
{
    for(size_t i=0;i<hardware->output_count;i++)
        if(!strcmp(hardware->outputs[i].name,name))return (int)i;
    return -1;
}
static bool board_exposes(const access_board_t *board,int pin)
{
    const uint64_t bit=UINT64_C(1)<<(unsigned)pin;
    return (board->gpio&bit) && !(board->reserved_gpio&bit);
}
// The board template describes how the board is built. It never contains
// installation outputs; existing outputs are kept and checked against it.
static skac_result_t template_edit(access_settings_t *s,const cJSON *o,const char **error)
{
    static char message[128];
    uint32_t schema=0;
    access_board_t board;
    if(!board_read(o,s->hardware.target,&board)) {
        *error="Use a schema 4 board template with name, target, gpio, reserved_gpio, led and button.";
        return SKAC_INVALID;
    }
    (void)number(o,"schema",4,&schema);
    if(schema==3 && cJSON_GetArraySize(field(o,"outputs"))) {
        *error="Board templates do not contain outputs. Remove the outputs list and manage outputs on the Outputs page.";
        return SKAC_INVALID;
    }
    skac_config_t next=s->hardware;
    if(!board_roles(o,&next)) {
        *error="led and button must be null or {\"gpio\":n,\"active_low\":true|false}.";
        return SKAC_INVALID;
    }
    const int roles[]={next.led_gpio,next.button_gpio};
    for(size_t i=0;i<2;i++)if(roles[i]!=SKAC_GPIO_UNUSED && !board_exposes(&board,roles[i])) {
        *error="The LED or button must use an exposed, unreserved GPIO.";
        return SKAC_CONFLICT;
    }
    for(size_t i=0;i<next.output_count;i++)if(!board_exposes(&board,next.outputs[i].gpio)) {
        snprintf(message,sizeof(message),"Output \"%.40s\" uses GPIO %d, which this template does not expose.",
                 next.outputs[i].name,next.outputs[i].gpio);
        *error=message;return SKAC_CONFLICT;
    }
    if(skac_config_validate(&next)!=SKAC_OK) {
        *error="The LED or button conflicts with a configured output or cannot be used on this chip.";
        return SKAC_CONFLICT;
    }
    if(s->hardware.generation>=UINT32_MAX) {
        *error="Hardware generation is exhausted.";return SKAC_CAPACITY;
    }
    next.generation=s->hardware.generation+1u;
    s->board=board;
    s->hardware=next;
    s->core.policy.hardware_generation=next.generation;
    return SKAC_OK;
}
static const char *action_using_output(const access_settings_t *s,size_t output)
{
    for(size_t i=0;i<s->core.policy.action_count;i++)
        if(s->core.policy.actions[i].kind!=SKAC_ACTION_MQTT && s->core.policy.actions[i].kind!=SKAC_ACTION_HTTP &&
           s->core.policy.actions[i].output_index==output)return s->actions[i].name;
    return NULL;
}
// Outputs describe what the installation connects to the board.
static skac_result_t output_edit(access_settings_t *s,const cJSON *o,const char **error)
{
    static char message[128];
    const cJSON *member;
    cJSON_ArrayForEach(member,o) {
        const char *key=member->string;
        if(!key || (strcmp(key,"op") && strcmp(key,"revision") && strcmp(key,"original") &&
           strcmp(key,"name") && strcmp(key,"gpio") && strcmp(key,"active_low") && strcmp(key,"enabled")))
            return SKAC_INVALID;
    }
    if(!s->board.configured) {
        *error="Apply a board template in System before adding outputs.";
        return SKAC_CONFLICT;
    }
    char original[SKAC_OUTPUT_NAME_SIZE]="";
    const cJSON *previous_name=field(o,"original");
    if(previous_name && !cJSON_IsNull(previous_name) &&
       !text(o,"original",original,sizeof(original),false))return SKAC_INVALID;
    size_t index=s->hardware.output_count;
    if(original[0]) {
        const int found=output_by_name(&s->hardware,original);
        if(found<0) {*error="This output no longer exists. Refresh and try again.";return SKAC_NOT_FOUND;}
        index=(size_t)found;
    } else if(index>=SKAC_MAX_OUTPUTS) {
        *error="Output limit reached.";return SKAC_CAPACITY;
    }
    skac_output_t output={0};
    uint32_t gpio;
    const cJSON *polarity=field(o,"active_low"),*enabled=field(o,"enabled");
    if(!text(o,"name",output.name,sizeof(output.name),true) || !skac_label_valid(output.name,sizeof(output.name))) {
        *error="Enter an output name of at most 31 bytes.";return SKAC_INVALID;
    }
    if(!number(o,"gpio",63,&gpio)) {*error="Select a GPIO.";return SKAC_INVALID;}
    if(!cJSON_IsBool(polarity) || (enabled && !cJSON_IsBool(enabled)))return SKAC_INVALID;
    output.gpio=(int8_t)gpio;
    output.active_low=cJSON_IsTrue(polarity);
    output.disabled=enabled && !cJSON_IsTrue(enabled);
    for(size_t i=0;i<s->hardware.output_count;i++)
        if(i!=index && !strcmp(s->hardware.outputs[i].name,output.name)) {
            *error="Another output already uses this name.";return SKAC_CONFLICT;
        }
    if(!board_exposes(&s->board,output.gpio)) {
        snprintf(message,sizeof(message),"GPIO %u is not available on this board template.",(unsigned)gpio);
        *error=message;return SKAC_CONFLICT;
    }
    skac_config_t next=s->hardware;
    next.outputs[index]=output;
    if(index==next.output_count)++next.output_count;
    if(skac_config_validate(&next)!=SKAC_OK) {
        snprintf(message,sizeof(message),"GPIO %u cannot drive an output on this chip.",(unsigned)gpio);
        for(size_t i=0;i<next.output_count;i++)if(i!=index && next.outputs[i].gpio==output.gpio)
            snprintf(message,sizeof(message),"GPIO %u is already used by output \"%.40s\".",(unsigned)gpio,next.outputs[i].name);
        if(next.led_gpio==output.gpio)snprintf(message,sizeof(message),"GPIO %u is the board status LED.",(unsigned)gpio);
        if(next.button_gpio==output.gpio)snprintf(message,sizeof(message),"GPIO %u is the board button.",(unsigned)gpio);
        *error=message;return SKAC_CONFLICT;
    }
    if(s->hardware.generation>=UINT32_MAX) {*error="Hardware generation is exhausted.";return SKAC_CAPACITY;}
    const skac_config_t previous=s->hardware;
    next.generation=previous.generation+1u;
    s->hardware=next;
    s->core.policy.output_count=next.output_count;
    s->core.policy.hardware_generation=next.generation;
    // Changed wiring, polarity or enable state disables the grants that use it for review.
    access_settings_revalidate_wiring(s,&previous);
    return SKAC_OK;
}
static skac_result_t output_delete(access_settings_t *s,const cJSON *o,const char **error)
{
    static char message[160];
    const cJSON *name=field(o,"name");
    if(!cJSON_IsString(name))return SKAC_INVALID;
    const int found=output_by_name(&s->hardware,name->valuestring);
    if(found<0) {*error="This output no longer exists. Refresh and try again.";return SKAC_NOT_FOUND;}
    const size_t index=(size_t)found;
    const char *user=action_using_output(s,index);
    if(user) {
        snprintf(message,sizeof(message),"Output is used by action \"%.80s\". Delete or change that action first.",user);
        *error=message;return SKAC_CONFLICT;
    }
    if(s->hardware.generation>=UINT32_MAX) {*error="Hardware generation is exhausted.";return SKAC_CAPACITY;}
    memmove(&s->hardware.outputs[index],&s->hardware.outputs[index+1],
            (s->hardware.output_count-index-1u)*sizeof(skac_output_t));
    memset(&s->hardware.outputs[--s->hardware.output_count],0,sizeof(skac_output_t));
    for(size_t i=0;i<s->core.policy.action_count;i++) {
        skac_action_t *action=&s->core.policy.actions[i];
        if(action->kind!=SKAC_ACTION_MQTT && action->kind!=SKAC_ACTION_HTTP && action->output_index>index)--action->output_index;
    }
    ++s->hardware.generation;
    s->core.policy.output_count=s->hardware.output_count;
    s->core.policy.hardware_generation=s->hardware.generation;
    return SKAC_OK;
}
skac_result_t access_settings_restore_edit(access_settings_t *s, const cJSON *o, const char **error)
{
    *error = "Invalid configuration";
    const cJSON *op = cJSON_IsObject(o) ? field(o, "op") : NULL;
    if (!s || !cJSON_IsString(op) || strcmp(op->valuestring, "restore") ||
        s->revision >= UINT32_MAX - 1)
        return SKAC_INVALID;
    const uint32_t revision = s->revision;
    const skac_config_t previous = s->hardware;
    access_device_t devices[SKAC_MAX_KEYPADS];
    const size_t count = s->device_count;
    memcpy(devices, s->devices, sizeof(devices));
    if (previous.generation >= UINT32_MAX)
        return SKAC_CAPACITY;
    access_settings_release(s);
    if (access_settings_restore(field(o, "snapshot"), previous.target, s) != SKAC_OK) {
        *error = "Invalid or incompatible access configuration";
        return SKAC_INVALID;
    }
    access_settings_redact_http(s);
    if (s->device_count != count) {
        *error = "Configuration must retain every currently associated keypad.";
        return SKAC_CONFLICT;
    }
    for (size_t i = 0; i < count; ++i) {
        bool known = false;
        for (size_t j = 0; j < count; ++j)
            known |= devices[j].id == s->devices[i].id &&
                     devices[j].generation == s->devices[i].generation;
        if (!known) {
            *error = "Configuration references an unknown or re-paired keypad. Learn it again before restoring.";
            return SKAC_CONFLICT;
        }
    }
    access_settings_revalidate_wiring(s, &previous);
    s->revision = revision;
    s->hardware.generation = previous.generation + 1;
    s->core.policy.hardware_generation = previous.generation + 1;
    const skac_result_t result = access_settings_validate(s);
    if (result == SKAC_OK)
        ++s->revision;
    else
        *error = "Invalid configuration";
    return result;
}
// The in-place edit API leaves its argument untouched on failure, so JSON
// restore needs a second private profile here. The native manager restores
// over its own candidate instead. Keep it on the heap: a profile exceeds the
// native HTTP task's entire stack.
static skac_result_t restore_edit_profile(access_settings_t *settings, const cJSON *o,
                                          const char **error)
{
    access_settings_t *restored = malloc(sizeof(*restored));
    if (!restored) {
        *error = "Not enough memory for JSON restore. Use a compact .skac backup.";
        return SKAC_CAPACITY;
    }
    access_settings_clone(restored, settings);
    const skac_result_t result = access_settings_restore_edit(restored, o, error);
    if (result == SKAC_OK)
        access_settings_move(settings, restored);
    access_settings_release(restored);
    free(restored);
    return result;
}
skac_result_t access_settings_edit(access_settings_t *s, const cJSON *o, const char **error)
{
    *error = "Invalid configuration";
    if (!s || !cJSON_IsObject(o) || s->revision >= UINT32_MAX - 1)
        return SKAC_INVALID;
    const cJSON *op = field(o, "op");
    if (!cJSON_IsString(op))
        return SKAC_INVALID;
    if (!strcmp(op->valuestring,"revoke_keypad")) {
        uint64_t id;uint32_t generation;const cJSON *keypad=field(o,"keypad");
        if(!cJSON_IsString(keypad)||!access_device_id(keypad->valuestring,&id)||!number(o,"generation",UINT32_MAX,&generation)||!device(s,id,generation))return SKAC_INVALID;
        for(size_t i=0;i<s->core.policy.credential_count;i++)if(s->core.policy.credentials[i].key.keypad==id)s->core.policy.credentials[i].enabled=false;
        for(size_t i=0;i<s->core.policy.rule_count;i++)if(s->core.policy.rules[i].event_kind==SKAC_EVENT_LOCK&&s->core.policy.rules[i].keypad==id)s->core.policy.rules[i].enabled=false;
        ++s->revision;return SKAC_OK;
    }
    if (!strcmp(op->valuestring, "restore"))
        return restore_edit_profile(s, o, error);
    if (!strcmp(op->valuestring, "reset")) {
        const uint32_t revision = s->revision;
        const uint64_t generation = s->hardware.generation;
        const skac_target_t target = s->hardware.target;
        access_device_t devices[SKAC_MAX_KEYPADS];
        const size_t count = s->device_count;
        memcpy(devices, s->devices, sizeof(devices));
        if (generation >= UINT32_MAX)
            return SKAC_CAPACITY;
        access_settings_release(s);
        access_settings_init(s, target);
        s->device_count = count;
        memcpy(s->devices, devices, sizeof(devices));
        for (size_t i = 0; i < count; i++)
            s->devices[i].lock_name[0] = 0;
        s->revision = revision;
        s->hardware.generation = generation + 1;
        s->core.policy.hardware_generation = generation + 1;
    } else if (!strcmp(op->valuestring, "output")) {
        const skac_result_t changed=output_edit(s,o,error);
        if(changed!=SKAC_OK)return changed;
    } else if (!strcmp(op->valuestring, "delete_output")) {
        const skac_result_t removed=output_delete(s,o,error);
        if(removed!=SKAC_OK)return removed;
    } else if (!strcmp(op->valuestring, "delete_action")) {
        uint32_t id;
        if (!number(o, "id", UINT32_MAX, &id))
            return SKAC_INVALID;
        for (size_t i = 0; i < s->core.policy.rule_count; i++)
            for (size_t j = 0; j < s->core.policy.rules[i].action_count; j++)
                if (s->core.policy.rules[i].action_ids[j] == id) {
                    *error =
                        "This action is assigned to a credential. Unassign it before deleting.";
                    return SKAC_CONFLICT;
                }
        size_t index = s->core.policy.action_count;
        for (size_t i = 0; i < index; i++)
            if (s->core.policy.actions[i].id == id) {
                index = i;
                break;
            }
        if (index == s->core.policy.action_count)
            return SKAC_NOT_FOUND;
        if (s->core.policy.actions[index].kind == SKAC_ACTION_HTTP)
            access_http_release(&s->actions[index]);
        memmove(&s->core.policy.actions[index], &s->core.policy.actions[index + 1],
                (s->core.policy.action_count - index - 1) * sizeof(skac_action_t));
        memmove(&s->actions[index], &s->actions[index + 1],
                (s->core.policy.action_count - index - 1) * sizeof(access_action_info_t));
        --s->core.policy.action_count;
        memset(&s->core.policy.actions[s->core.policy.action_count], 0, sizeof(skac_action_t));
        memset(&s->actions[s->core.policy.action_count], 0, sizeof(access_action_info_t));
        for (size_t i = 0; i < s->core.policy.action_count; i++)
            if (s->core.policy.actions[i].kind == SKAC_ACTION_MQTT)
                s->core.policy.actions[i].mqtt_reference = (uint16_t)(i + 1);
            else if(s->core.policy.actions[i].kind==SKAC_ACTION_HTTP)
                s->core.policy.actions[i].http_reference=(uint16_t)(i+1);
    } else if (!strcmp(op->valuestring, "delete_template")) {
        if (!s->board.configured)
            return SKAC_NOT_FOUND;
        if (s->hardware.generation >= UINT32_MAX)
            return SKAC_CAPACITY;
        if (s->hardware.output_count) {
            *error = "Delete the configured outputs before removing the board template.";
            return SKAC_CONFLICT;
        }
        memset(&s->board, 0, sizeof(s->board));
        s->hardware.led_gpio=s->hardware.button_gpio=SKAC_GPIO_UNUSED;
        s->hardware.led_active_low=s->hardware.button_active_low=false;
        ++s->hardware.generation;
        s->core.policy.hardware_generation = s->hardware.generation;
    } else if (!strcmp(op->valuestring, "peripherals")) {
        *error="LED and button assignments belong in the board template (led/button).";
        return SKAC_UNSUPPORTED;
    } else if (!strcmp(op->valuestring, "template")) {
        const skac_result_t applied=template_edit(s,o,error);
        if(applied!=SKAC_OK)return applied;
    } else if (!strcmp(op->valuestring, "action")) {
        uint32_t id;
        if (!number(o, "id", UINT32_MAX - 1, &id))
            return SKAC_INVALID;
        size_t index = s->core.policy.action_count;
        for (size_t i = 0; i < s->core.policy.action_count; i++)
            if (s->core.policy.actions[i].id == id) {
                index = i;
                break;
            }
        if (id && index == s->core.policy.action_count)
            return SKAC_NOT_FOUND;
        if (index == SKAC_MAX_ACTIONS) {
            *error = "Action limit reached";
            return SKAC_CAPACITY;
        }
        skac_action_t action = {0};
        access_action_info_t info = {0};
        const cJSON *kind = field(o, "kind");
        if (!cJSON_IsString(kind) || !text(o, "name", info.name, sizeof(info.name), true) ||
            !skac_label_valid(info.name, sizeof(info.name))) {
            *error = "Enter a valid action name.";
            return SKAC_INVALID;
        }
        const cJSON *enabled=field(o,"enabled");
        if(enabled&&!cJSON_IsBool(enabled))return SKAC_INVALID;
        action.disabled=enabled?!cJSON_IsTrue(enabled):(id?s->core.policy.actions[index].disabled:false);
        action.id = id;
        if (!id) {
            action.id = 1;
            for (size_t i = 0; i < s->core.policy.action_count; i++)
                if (s->core.policy.actions[i].id >= action.id)
                    action.id = s->core.policy.actions[i].id + 1;
        }
        if (!strcmp(kind->valuestring, "http")) {
            if(field(o,"output") || field(o,"pulse_ms") || field(o,"topic") || field(o,"payload"))
                return SKAC_INVALID;
            action.kind=SKAC_ACTION_HTTP;
            action.http_reference=(uint16_t)(index+1);
            const cJSON *escape_field = field(o, "escape_mode");
            if (escape_field) {
                if (!cJSON_IsString(escape_field) ||
                    (strcmp(escape_field->valuestring, "text") &&
                     strcmp(escape_field->valuestring, "json"))) {
                    *error = "Invalid escape mode. Use text or json.";
                    return SKAC_INVALID;
                }
                action.escape_mode = !strcmp(escape_field->valuestring, "json")
                    ? SKAC_ESCAPE_JSON : SKAC_ESCAPE_TEXT;
            } else if (id && s->core.policy.actions[index].kind == SKAC_ACTION_HTTP) {
                action.escape_mode = s->core.policy.actions[index].escape_mode;
            } else {
                action.escape_mode = SKAC_ESCAPE_TEXT;
            }
            uint32_t timeout=3000;
            if(field(o,"timeout_ms") && !number(o,"timeout_ms",10000,&timeout))return SKAC_INVALID;
            const cJSON *url=field(o,"url"),*method=field(o,"method"),*headers=field(o,"headers"),*body=field(o,"body");
            const cJSON *secrets_configured=field(o,"secrets_configured");
            const cJSON *mode=field(o,"auth_mode"),*token=field(o,"bearer_token");
            if ((mode && (!cJSON_IsString(mode) || (strcmp(mode->valuestring, "none") &&
                                                   strcmp(mode->valuestring, "bearer")))) ||
                (token && (!cJSON_IsString(token) || !mode || strcmp(mode->valuestring, "bearer")))) {
                *error = "Choose None or Bearer Token for HTTP authentication.";
                return SKAC_INVALID;
            }
            if(secrets_configured && !cJSON_IsBool(secrets_configured))return SKAC_INVALID;
            if(!(id && !url && !headers && !body && !method) && !cJSON_IsString(method))
                return SKAC_INVALID;
            if((headers && !cJSON_IsString(headers)) || (body && !cJSON_IsString(body)))
                return SKAC_INVALID;
            access_http_method_t http_method=!method?ACCESS_HTTP_GET:!strcmp(method->valuestring,"GET")?ACCESS_HTTP_GET:
                !strcmp(method->valuestring,"POST")?ACCESS_HTTP_POST:
                !strcmp(method->valuestring,"PUT")?ACCESS_HTTP_PUT:
                !strcmp(method->valuestring,"PATCH")?ACCESS_HTTP_PATCH:
                !strcmp(method->valuestring,"DELETE")?ACCESS_HTTP_DELETE:0;
            if(secrets_configured && !cJSON_IsTrue(secrets_configured)) {
                if (mode)
                    return SKAC_INVALID;
                action.disabled=true;
                info.http.method=(uint8_t)http_method;
                info.http.timeout_ms=(uint16_t)timeout;
            } else if(id && !url && !headers && !body && !mode) {
                if (s->core.policy.actions[index].kind != SKAC_ACTION_HTTP || (method && !http_method))
                    return SKAC_INVALID;
                info = s->actions[index];
                access_http_retain(&info);
                snprintf(info.name, sizeof(info.name), "%s", field(o, "name")->valuestring);
                if (method) info.http.method = (uint8_t)http_method;
                if (field(o, "timeout_ms")) info.http.timeout_ms = (uint16_t)timeout;
            } else {
                if (!cJSON_IsString(url))
                    return SKAC_INVALID;
                const access_action_info_t *saved = id && s->core.policy.actions[index].kind == SKAC_ACTION_HTTP
                    ? &s->actions[index] : NULL;
                const skac_result_t packed = pack_http_edit(&info, http_method, (uint16_t)timeout,
                    url->valuestring, headers ? headers->valuestring : "", body ? body->valuestring : "",
                    saved, mode, token, error);
                if (packed != SKAC_OK)
                    return packed;
            }
            if (!access_http_storage_valid(&info)) {
                access_http_release(&info);
                return SKAC_INVALID;
            }
            const char *saved_url;
            access_http_unpack(&info, &saved_url, NULL, NULL);
            if (!*saved_url && !action.disabled) {
                *error = "Enter private HTTP request details before enabling this action.";
                access_http_release(&info);
                return SKAC_INVALID;
            }
        } else if (!strcmp(kind->valuestring, "mqtt")) {
            if(field(o,"pulse_ms"))return SKAC_INVALID;
            action.kind = SKAC_ACTION_MQTT;
            action.mqtt_reference = (uint16_t)(index + 1);
            const cJSON *escape_field = field(o, "escape_mode");
            if (escape_field) {
                if (!cJSON_IsString(escape_field) ||
                    (strcmp(escape_field->valuestring, "text") &&
                     strcmp(escape_field->valuestring, "json"))) {
                    *error = "Invalid escape mode. Use text or json.";
                    return SKAC_INVALID;
                }
                action.escape_mode = !strcmp(escape_field->valuestring, "json")
                    ? SKAC_ESCAPE_JSON : SKAC_ESCAPE_TEXT;
            } else if (id && s->core.policy.actions[index].kind == SKAC_ACTION_MQTT) {
                action.escape_mode = s->core.policy.actions[index].escape_mode;
            } else {
                action.escape_mode = SKAC_ESCAPE_TEXT;
            }
            if (!text(o, "topic", info.topic, sizeof(info.topic), true) ||
                !text(o, "payload", info.payload, sizeof(info.payload), false))
                return SKAC_INVALID;
            // Validate before the profile is touched so a rejected edit leaves it intact.
            if (strchr(info.topic, '#') || strchr(info.topic, '+')) {
                *error = "MQTT topics cannot contain wildcards (# or +).";
                return SKAC_INVALID;
            }
        } else {
            if (field(o, "escape_mode")) return SKAC_INVALID;
            uint32_t pulse_ms=0;
            const cJSON *output_name=field(o,"output"),*duration=field(o,"pulse_ms");
            if(!cJSON_IsString(output_name))return SKAC_INVALID;
            const int output=output_by_name(&s->hardware,output_name->valuestring);
            if(output<0)return SKAC_NOT_FOUND;
            action.output_index=(uint8_t)output;
            action.kind = !strcmp(kind->valuestring, "pulse") ? SKAC_ACTION_PULSE
                          : !strcmp(kind->valuestring, "on")  ? SKAC_ACTION_SET_ACTIVE
                          : !strcmp(kind->valuestring, "off") ? SKAC_ACTION_SET_INACTIVE
                          : !strcmp(kind->valuestring, "toggle") ? SKAC_ACTION_TOGGLE : 0;
            if(!action.kind)return SKAC_INVALID;
            if(action.kind==SKAC_ACTION_PULSE) {
                if(!number(o,"pulse_ms",SKAC_PULSE_MAX_MS,&pulse_ms) || !pulse_ms)return SKAC_INVALID;
                action.pulse_ms=pulse_ms;
            } else if(duration)return SKAC_INVALID;
        }
        if (!access_action_template_check(&action, &info, error)) {
            if (action.kind == SKAC_ACTION_HTTP)
                access_http_release(&info);
            return SKAC_INVALID;
        }
        if (index < s->core.policy.action_count && s->core.policy.actions[index].kind == SKAC_ACTION_HTTP)
            access_http_release(&s->actions[index]);
        s->core.policy.actions[index] = action;
        s->actions[index] = info;
        if (index == s->core.policy.action_count)
            ++s->core.policy.action_count;
    } else if (!strcmp(op->valuestring, "schedule") || !strcmp(op->valuestring, "delete_schedule")) {
        uint32_t slot;
        const bool remove = !strcmp(op->valuestring, "delete_schedule");
        static const char *const keys[] = {"op", "revision", "slot"};
        if (!number(o, "slot", SKAC_SCHEDULES, &slot) || !slot || (remove && !only_keys(o, keys, 3)))
            return SKAC_INVALID;
        skac_schedule_t *schedule = &s->core.policy.schedules[slot - 1u];
        if (remove) {
            for (size_t i = 0; i < s->core.policy.credential_count; i++)
                if (s->core.policy.credentials[i].schedule == slot) {
                    *error = "This schedule is assigned to a credential. Unassign it before deleting.";
                    return SKAC_CONFLICT;
                }
            memset(schedule, 0, sizeof(*schedule));
        } else if (!schedule_edit(schedule, o)) {
            *error = "Check the schedule name, days and times.";
            return SKAC_INVALID;
        }
    } else if (!strcmp(op->valuestring, "delete_credential")) {
        uint64_t id;
        uint32_t generation, reference;
        const cJSON *keypad = field(o, "keypad"), *method = field(o, "method");
        if (!cJSON_IsString(keypad) || !access_device_id(keypad->valuestring, &id) ||
            !number(o, "generation", UINT32_MAX, &generation) || !device(s, id, generation) ||
            !cJSON_IsString(method) || !number(o, "reference", UINT32_MAX, &reference))
            return SKAC_INVALID;
        const skac_method_t type = !strcmp(method->valuestring, "PIN") ? SKAC_METHOD_PIN
                                   : !strcmp(method->valuestring, "Fingerprint") ? SKAC_METHOD_FINGERPRINT
                                   : !strcmp(method->valuestring, "NFC") ? SKAC_METHOD_NFC
                                                                         : SKAC_METHOD_NONE;
        const bool lock = !strcmp(method->valuestring, "Lock");
        if ((type == SKAC_METHOD_NONE && !lock) || (lock && reference))
            return SKAC_INVALID;
        uint32_t credential_id = 0;
        if (lock) {
            size_t device_index = 0;
            while (device_index < s->device_count && s->devices[device_index].id != id)
                ++device_index;
            if (device_index == s->device_count)
                return SKAC_NOT_FOUND;
            const uint32_t rule_id = UINT32_C(0x80000000) + (uint32_t)device_index;
            remove_rule(s, rule_id);
            s->devices[device_index].lock_name[0] = 0;
        } else {
            size_t index = 0;
            while (index < s->core.policy.credential_count) {
                const skac_credential_key_t *key = &s->core.policy.credentials[index].key;
                if (key->keypad == id && key->pairing_generation == generation &&
                    key->method == type && key->device_reference == reference)
                    break;
                ++index;
            }
            if (index == s->core.policy.credential_count) {
                const skac_result_t valid=access_settings_validate(s);
                if(valid==SKAC_OK)++s->revision;
                return valid; // Also forget a discovered, not-yet-saved reference.
            }
            credential_id = s->core.policy.credentials[index].id;
            memmove(&s->core.policy.credentials[index], &s->core.policy.credentials[index + 1],
                    (s->core.policy.credential_count - index - 1) * sizeof(skac_credential_t));
            memset(&s->core.policy.credentials[--s->core.policy.credential_count], 0,
                   sizeof(skac_credential_t));
            for (size_t i = 0; i < s->core.policy.rule_count;)
                if (s->core.policy.rules[i].credential_id == credential_id)
                    remove_rule(s, s->core.policy.rules[i].id);
                else
                    ++i;
        }
    } else if (!strcmp(op->valuestring, "credential")) {
        uint64_t id;
        uint32_t generation, reference;
        const cJSON *keypad = field(o, "keypad"), *method = field(o, "method"),
                    *enabled = field(o, "enabled"), *actions = field(o, "actions"),
                    *conditions = field(o, "conditions"), *single_use = field(o, "single_use");
        static const char *const keys[] = {"op", "revision", "keypad", "generation", "method",
            "reference", "name", "enabled", "actions", "conditions", "schedule", "single_use",
            "consumed"}; // consumed: checked by the manager (stale single-use editor)
        char name[ACCESS_LABEL_SIZE];
        uint32_t schedule = 0;
        uint8_t condition_bits = 0;
        if (!only_keys(o, keys, sizeof(keys) / sizeof(keys[0])) ||
            (field(o, "schedule") && !number(o, "schedule", SKAC_SCHEDULES, &schedule)) ||
            (single_use && !cJSON_IsBool(single_use)) ||
            (conditions && (!cJSON_IsArray(conditions) || !cJSON_IsArray(actions) ||
                            cJSON_GetArraySize(conditions) != cJSON_GetArraySize(actions))))
            return SKAC_INVALID;
        for (int i = 0; conditions && i < cJSON_GetArraySize(conditions); i++) {
            const cJSON *c = cJSON_GetArrayItem(conditions, i);
            unsigned value = 0;
            while (value < 3u && (!cJSON_IsString(c) || strcmp(c->valuestring, condition_names[value]))) ++value;
            if (value == 3u || i >= (int)SKAC_RULE_ACTIONS) return SKAC_INVALID;
            condition_bits |= (uint8_t)(value << (2u * (unsigned)i));
        }
        if (!cJSON_IsString(keypad) || !access_device_id(keypad->valuestring, &id) ||
            !number(o, "generation", UINT32_MAX, &generation) || !device(s, id, generation) ||
            !cJSON_IsString(method) || !number(o, "reference", UINT32_MAX, &reference) ||
            !text(o, "name", name, sizeof(name), true) || !skac_label_valid(name, sizeof(name)) ||
            !cJSON_IsBool(enabled) ||
            !cJSON_IsArray(actions) || cJSON_GetArraySize(actions) > (int)SKAC_RULE_ACTIONS)
            return SKAC_INVALID;
        skac_method_t type = !strcmp(method->valuestring, "PIN")           ? SKAC_METHOD_PIN
                             : !strcmp(method->valuestring, "Fingerprint") ? SKAC_METHOD_FINGERPRINT
                             : !strcmp(method->valuestring, "NFC")         ? SKAC_METHOD_NFC
                                                                           : SKAC_METHOD_NONE;
        const bool lock = !strcmp(method->valuestring, "Lock");
        if ((type == SKAC_METHOD_NONE && !lock) || (lock && reference))
            return SKAC_INVALID;
        if (lock && (schedule || cJSON_IsTrue(single_use) || condition_bits)) {
            *error = "The Lock button has no schedule, single use or denied-access actions.";
            return SKAC_INVALID;
        }
        if (schedule && !s->core.policy.schedules[schedule - 1u].window_count) {
            *error = "Select an existing schedule.";
            return SKAC_INVALID;
        }
        uint32_t rule_id = 0, credential_id = 0;
        if (lock) {
            for (size_t i = 0; i < s->device_count; i++)
                if (s->devices[i].id == id) {
                    rule_id = UINT32_C(0x80000000) + (uint32_t)i;
                    snprintf(s->devices[i].lock_name, ACCESS_LABEL_SIZE, "%s", name);
                    break;
                }
        } else {
            size_t index = s->core.policy.credential_count;
            for (size_t i = 0; i < index; i++) {
                skac_credential_key_t *key = &s->core.policy.credentials[i].key;
                if (key->keypad == id && key->pairing_generation == generation &&
                    key->method == type && key->device_reference == reference) {
                    index = i;
                    break;
                }
            }
            if (index == SKAC_MAX_CREDENTIALS) {
                *error = "Credential limit reached";
                return SKAC_CAPACITY;
            }
            skac_credential_t *credential = &s->core.policy.credentials[index];
            if (index == s->core.policy.credential_count) {
                credential->id = 1;
                for (size_t i = 0; i < index; i++)
                    if (s->core.policy.credentials[i].id >= credential->id)
                        credential->id = s->core.policy.credentials[i].id + 1;
                ++s->core.policy.credential_count;
            }
            credential->key = (skac_credential_key_t){id, generation, type, reference};
            credential->enabled = cJSON_IsTrue(enabled);
            credential->schedule = (uint8_t)schedule;
            credential->single_use = cJSON_IsTrue(single_use);
            snprintf(credential->label, sizeof(credential->label), "%s", name);
            credential_id = credential->id;
            rule_id = credential_id;
        }
        remove_rule(s, rule_id);
        const int count = cJSON_GetArraySize(actions);
        if (count) {
            if (s->core.policy.rule_count == SKAC_MAX_RULES) {
                *error = "Rule limit reached";
                return SKAC_CAPACITY;
            }
            // A credential rule stays enabled: the credential's own flag decides
            // between OK and denied, so KO/ALWAYS assignments still run when it
            // is disabled (ADR-041). The Lock rule's flag is its on/off switch.
            skac_rule_t rule = {.id = rule_id,
                                .enabled = lock ? cJSON_IsTrue(enabled) : true,
                                .conditions = condition_bits,
                                .event_kind = lock ? SKAC_EVENT_LOCK : SKAC_EVENT_CREDENTIAL,
                                .credential_id = credential_id,
                                .action_count = (uint8_t)count};
            if (lock) {
                rule.keypad = id;
                rule.pairing_generation = generation;
            }
            for (int i = 0; i < count; i++) {
                const cJSON *a = cJSON_GetArrayItem(actions, i);
                if (!cJSON_IsNumber(a) || a->valuedouble < 1 || a->valuedouble >= UINT32_MAX ||
                    floor(a->valuedouble) != a->valuedouble)
                    return SKAC_INVALID;
                rule.action_ids[i] = (uint32_t)a->valuedouble;
            }
            s->core.policy.rules[s->core.policy.rule_count++] = rule;
        }
    } else
        return SKAC_UNSUPPORTED;
    skac_result_t result = access_settings_validate(s);
    if (result == SKAC_OK)
        ++s->revision;
    else
        *error = "Check GPIO conflicts, output wiring and selected actions.";
    return result;
}
static bool rule_export(const access_settings_t *s, cJSON *o, uint32_t rule_id)
{
    cJSON *actions = cJSON_AddArrayToObject(o, "actions"),
          *conditions = cJSON_AddArrayToObject(o, "conditions");
    if (!actions || !conditions)
        return false;
    for (size_t i = 0; i < s->core.policy.rule_count; i++)
        if (s->core.policy.rules[i].id == rule_id)
            for (size_t j = 0; j < s->core.policy.rules[i].action_count; j++)
                if (!cJSON_AddItemToArray(
                        actions, cJSON_CreateNumber(s->core.policy.rules[i].action_ids[j])) ||
                    !cJSON_AddItemToArray(conditions, cJSON_CreateString(
                        condition_names[SKAC_RULE_CONDITION(&s->core.policy.rules[i], j)])))
                    return false;
    return true;
}
static bool legacy_output_list_read(const cJSON *list,skac_config_t *hardware,
                                   char modes[SKAC_MAX_OUTPUTS],uint32_t durations[SKAC_MAX_OUTPUTS])
{
    if(!cJSON_IsArray(list) || cJSON_GetArraySize(list)>(int)SKAC_MAX_OUTPUTS)return false;
    cJSON *canonical=cJSON_CreateArray();
    if(!canonical)return false;
    const cJSON *item;
    bool ok=true;
    cJSON_ArrayForEach(item,list) {
        uint32_t index,gpio,pulse;const cJSON *mode=field(item,"mode"),*active=field(item,"active_low"),*enabled=field(item,"enabled");
        char name[SKAC_OUTPUT_NAME_SIZE];
        if(!number(item,"index",SKAC_MAX_OUTPUTS-1,&index) || index!=hardware->output_count ||
           !number(item,"gpio",63,&gpio) || !text(item,"name",name,sizeof(name),true) ||
           !cJSON_IsBool(active) || (enabled && !cJSON_IsBool(enabled)) || !cJSON_IsString(mode) ||
           !number(item,"pulse_ms",SKAC_PULSE_MAX_MS,&pulse)) {ok=false;break;}
        const char *mode_name=mode->valuestring;
        if(!strcmp(mode_name,"pulse")) {if(!pulse){ok=false;break;}modes[index]=1;}
        else if(!strcmp(mode_name,"state")) {if(pulse){ok=false;break;}modes[index]=2;}
        else {ok=false;break;}
        durations[index]=pulse;
        cJSON *entry=cJSON_CreateObject();
        if(!entry || !cJSON_AddItemToArray(canonical,entry) ||
           !cJSON_AddStringToObject(entry,"name",name) || !cJSON_AddNumberToObject(entry,"gpio",gpio) ||
           !cJSON_AddBoolToObject(entry,"active_low",cJSON_IsTrue(active)) ||
           !cJSON_AddBoolToObject(entry,"enabled",!enabled || cJSON_IsTrue(enabled))) {ok=false;break;}
        hardware->output_count=(uint8_t)(index+1u);
    }
    if(ok)ok=output_list_read(canonical,hardware);
    cJSON_Delete(canonical);
    return ok;
}
cJSON *access_settings_export(const access_settings_t *s)
{
    cJSON *root = cJSON_CreateObject();
    if (!root)
        return NULL;
    if (!cJSON_AddNumberToObject(root, "schema", 5))
        goto failed;
    if (!cJSON_AddStringToObject(root, "target", skac_target_name(s->hardware.target)))
        goto failed;
    if (!cJSON_AddNumberToObject(root, "revision", s->revision))
        goto failed;
    if (!cJSON_AddNumberToObject(root, "hardware_generation", (double)s->hardware.generation))
        goto failed;
    cJSON *board=access_board_export(s);
    if (!board)goto failed;
    if (!cJSON_AddItemToObject(root,"board",board)) {
        cJSON_Delete(board);goto failed;
    }
    if (!output_list_export(root,&s->hardware))goto failed;
    cJSON *devices = cJSON_AddArrayToObject(root, "devices"),
          *actions = cJSON_AddArrayToObject(root, "actions"),
          *schedules = cJSON_AddArrayToObject(root, "schedules"),
          *credentials = cJSON_AddArrayToObject(root, "credentials");
    if (!devices || !actions || !schedules || !credentials)
        goto failed;
    for (size_t i = 0; i < SKAC_SCHEDULES; i++) {
        const skac_schedule_t *v = &s->core.policy.schedules[i];
        if (!v->window_count)
            continue;
        cJSON *o = cJSON_CreateObject(), *windows;
        if (!o || !cJSON_AddItemToArray(schedules, o) || !cJSON_AddNumberToObject(o, "slot", (double)(i + 1u)) ||
            !cJSON_AddStringToObject(o, "name", v->name) || !(windows = cJSON_AddArrayToObject(o, "windows")))
            goto failed;
        for (size_t w = 0; w < v->window_count; w++) {
            cJSON *x = cJSON_CreateObject();
            if (!x || !cJSON_AddItemToArray(windows, x) ||
                !cJSON_AddNumberToObject(x, "days", v->windows[w].days) ||
                !cJSON_AddNumberToObject(x, "start", v->windows[w].start) ||
                !cJSON_AddNumberToObject(x, "end", v->windows[w].end))
                goto failed;
        }
    }
    for (size_t i = 0; i < s->device_count; i++) {
        char id[18];
        access_device_text(s->devices[i].id, id);
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(devices, o);
        if (!cJSON_AddStringToObject(o, "id", id))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "generation", s->devices[i].generation))
            goto failed;
        if (!cJSON_AddStringToObject(o, "lock_name", s->devices[i].lock_name))
            goto failed;
        cJSON *lock = cJSON_CreateObject();
        if (!lock)
            goto failed;
        cJSON_AddItemToArray(credentials, lock);
        if (!cJSON_AddStringToObject(lock, "keypad", id))
            goto failed;
        if (!cJSON_AddNumberToObject(lock, "generation", s->devices[i].generation))
            goto failed;
        if (!cJSON_AddStringToObject(lock, "method", "Lock"))
            goto failed;
        if (!cJSON_AddNumberToObject(lock, "reference", 0))
            goto failed;
        if (!cJSON_AddStringToObject(
                lock, "name", s->devices[i].lock_name[0] ? s->devices[i].lock_name : "Lock button"))
            goto failed;
        bool enabled = false;
        for (size_t j = 0; j < s->core.policy.rule_count; j++)
            if (s->core.policy.rules[j].id == UINT32_C(0x80000000) + (uint32_t)i)
                enabled = s->core.policy.rules[j].enabled;
        if (!cJSON_AddBoolToObject(lock, "enabled", enabled) ||
            !cJSON_AddNumberToObject(lock, "schedule", 0) || !cJSON_AddBoolToObject(lock, "single_use", false))
            goto failed;
        if (!rule_export(s, lock, UINT32_C(0x80000000) + (uint32_t)i))
            goto failed;
    }
    for (size_t i = 0; i < s->core.policy.action_count; i++) {
        const skac_action_t *v = &s->core.policy.actions[i];
        const access_action_info_t *info = &s->actions[i];
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(actions, o);
        if (!cJSON_AddNumberToObject(o, "id", v->id))
            goto failed;
        if (!cJSON_AddStringToObject(o, "name", info->name))
            goto failed;
        if (!cJSON_AddBoolToObject(o,"enabled",!v->disabled))goto failed;
        if (!cJSON_AddStringToObject(o, "kind", kind_text(v->kind)))
            goto failed;
        if(v->kind!=SKAC_ACTION_MQTT && v->kind!=SKAC_ACTION_HTTP &&
           (v->output_index>=s->hardware.output_count ||
            !cJSON_AddStringToObject(o,"output",s->hardware.outputs[v->output_index].name)))
            goto failed;
        if(v->kind==SKAC_ACTION_PULSE && !cJSON_AddNumberToObject(o,"pulse_ms",v->pulse_ms))goto failed;
        if(v->kind==SKAC_ACTION_MQTT) {
            if (!cJSON_AddStringToObject(o, "escape_mode", v->escape_mode == SKAC_ESCAPE_JSON ? "json" : "text") ||
                !cJSON_AddStringToObject(o, "topic", info->topic) ||
                !cJSON_AddStringToObject(o, "payload", info->payload))goto failed;
        } else if(v->kind==SKAC_ACTION_HTTP) {
            if(!cJSON_AddStringToObject(o,"escape_mode",v->escape_mode==SKAC_ESCAPE_JSON?"json":"text") ||
               !cJSON_AddStringToObject(o,"method",access_http_method(info)) ||
               !cJSON_AddNumberToObject(o,"timeout_ms",info->http.timeout_ms) ||
               !cJSON_AddStringToObject(o,"url","") ||
               !cJSON_AddStringToObject(o,"headers","") ||
               !cJSON_AddStringToObject(o,"body","") ||
               !cJSON_AddBoolToObject(o,"secrets_configured",false))goto failed;
        }
    }
    for (size_t i = 0; i < s->core.policy.credential_count; i++) {
        const skac_credential_t *v = &s->core.policy.credentials[i];
        char id[18];
        access_device_text(v->key.keypad, id);
        cJSON *o = cJSON_CreateObject();
        if (!o)
            goto failed;
        cJSON_AddItemToArray(credentials, o);
        if (!cJSON_AddStringToObject(o, "keypad", id))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "generation", (double)v->key.pairing_generation))
            goto failed;
        if (!cJSON_AddStringToObject(o, "method", method_text(v->key.method)))
            goto failed;
        if (!cJSON_AddNumberToObject(o, "reference", v->key.device_reference))
            goto failed;
        if (!cJSON_AddStringToObject(o, "name", v->label))
            goto failed;
        if (!cJSON_AddBoolToObject(o, "enabled", v->enabled) ||
            !cJSON_AddNumberToObject(o, "schedule", v->schedule) ||
            !cJSON_AddBoolToObject(o, "single_use", v->single_use))
            goto failed;
        if (!rule_export(s, o, v->id))
            goto failed;
    }
    return root;
failed:
    cJSON_Delete(root);
    return NULL;
}
static skac_result_t restore_profile(const cJSON *root, skac_target_t target, access_settings_t *s)
{
    uint32_t schema, revision, generation;
    if (!number(root, "schema", 5, &schema) || schema < 1 ||
        !number(root, "revision", UINT32_MAX - 1, &revision) || !revision ||
        !number(root, "hardware_generation", UINT32_MAX, &generation) || !generation)
        return SKAC_CORRUPT;
    const cJSON *chip = field(root, "target");
    if (!skac_target_supported(target) || !cJSON_IsString(chip) ||
        strcmp(chip->valuestring, skac_target_name(target)))
        return SKAC_UNSUPPORTED;
    char legacy_modes[SKAC_MAX_OUTPUTS]={0};
    uint32_t legacy_durations[SKAC_MAX_OUTPUTS]={0};
    const cJSON *root_outputs=field(root,"outputs");
    // Schema 5 adds schedules and per-credential restrictions. Its members are
    // closed so that no restriction can be skipped; earlier schemas cannot carry them.
    static const char *const root_keys[] = {"schema", "target", "revision", "hardware_generation",
        "board", "outputs", "devices", "actions", "schedules", "credentials"};
    if ((schema == 5 && (!only_keys(root, root_keys, sizeof(root_keys) / sizeof(root_keys[0])) ||
                         !cJSON_IsArray(field(root, "schedules")))) ||
        (schema < 5 && field(root, "schedules")))
        return SKAC_CORRUPT;
    if(schema>=4) {
        // Board template and installation outputs are separate domains.
        if(field(root,"peripherals"))return SKAC_CORRUPT;
        const cJSON *board=field(root,"board");
        uint32_t board_schema=0;
        if(!board || (!cJSON_IsNull(board) &&
           (field(board,"op") || field(board,"revision") || !number(board,"schema",4,&board_schema) || board_schema!=4 ||
            !board_read(board,target,&s->board) || !board_roles(board,&s->hardware))) ||
           !output_list_read(root_outputs,&s->hardware))return SKAC_CORRUPT;
    } else if(schema==3) {
        // Earlier exports embedded installation outputs in the board template.
        if(root_outputs || field(root,"peripherals"))return SKAC_CORRUPT;
        const cJSON *board=field(root,"board");
        uint32_t board_schema=0;
        if(!board || (!cJSON_IsNull(board) &&
           (field(board,"op") || field(board,"revision") || !number(board,"schema",3,&board_schema) || board_schema!=3 ||
            !board_read(board,target,&s->board) || !board_roles(board,&s->hardware) ||
            !output_list_read(field(board,"outputs"),&s->hardware))))return SKAC_CORRUPT;
    } else if (schema==2) {
        const cJSON *board=field(root,"board");
        if (!board || (!cJSON_IsNull(board) && (!board_read(board,target,&s->board) || !board_roles(board,&s->hardware))))return SKAC_CORRUPT;
    }
    if(schema<3) {
        if(schema==1 && field(root,"board"))return SKAC_CORRUPT;
        if(!root_outputs || !legacy_output_list_read(root_outputs,&s->hardware,legacy_modes,legacy_durations))return SKAC_CORRUPT;
        if(schema==1) {
            for(size_t i=0;i<s->hardware.output_count;i++)
                s->board.gpio|=UINT64_C(1)<<(unsigned)s->hardware.outputs[i].gpio;
            if(s->hardware.output_count) {
                s->board.configured=true;
                snprintf(s->board.name,sizeof(s->board.name),"Migrated assigned pins");
            }
        }
    }
    s->hardware.generation=generation;
    s->core.policy.hardware_generation=generation;
    s->core.policy.output_count=s->hardware.output_count;
    const cJSON *peripherals = field(root, "peripherals");
    if (peripherals) {
        if (!cJSON_IsObject(peripherals))
            return SKAC_CORRUPT;
        const cJSON *board=field(root,"board");
        // Read old checkpoint exports only; never permit two authorities.
        if(field(board,"led") || field(board,"button") ||
           !gpio_selection(peripherals,"led_gpio",&s->hardware.led_gpio) ||
           !gpio_selection(peripherals,"button_gpio",&s->hardware.button_gpio) ||
           !cJSON_IsBool(field(peripherals,"led_active_low")) ||
           !cJSON_IsBool(field(peripherals,"button_active_low")))return SKAC_CORRUPT;
        s->hardware.led_active_low=cJSON_IsTrue(field(peripherals,"led_active_low"));
        s->hardware.button_active_low=cJSON_IsTrue(field(peripherals,"button_active_low"));
        if(schema==1) {
            const int pins[]={s->hardware.led_gpio,s->hardware.button_gpio};
            for(size_t i=0;i<2;i++)if(pins[i]!=SKAC_GPIO_UNUSED)
                s->board.gpio|=UINT64_C(1)<<(unsigned)pins[i];
            if(s->board.gpio) {
                s->board.configured=true;
                if(!s->board.name[0])snprintf(s->board.name,sizeof(s->board.name),"Migrated assigned pins");
            }
        }
    }
    const cJSON *devices = field(root, "devices");
    if (!cJSON_IsArray(devices) || cJSON_GetArraySize(devices) > (int)SKAC_MAX_KEYPADS)
        return SKAC_CORRUPT;
    const cJSON *item;
    cJSON_ArrayForEach(item, devices)
    {
        access_device_t *d = &s->devices[s->device_count++];
        const cJSON *id = field(item, "id");
        if (!cJSON_IsString(id) || !access_device_id(id->valuestring, &d->id) ||
            !number(item, "generation", UINT32_MAX, &d->generation) ||
            !text(item, "lock_name", d->lock_name, sizeof(d->lock_name), false))
            return SKAC_CORRUPT;
    }
    const char *lists[] = {"actions", "schedules", "credentials"},
               *ops[] = {"action", "schedule", "credential"};
    for (size_t i = 0; i < 3; i++) {
        const cJSON *list = field(root, lists[i]);
        if (i == 1 && !list)
            continue; // schema < 5
        const int limit = i == 0 ? SKAC_MAX_ACTIONS : i == 1 ? SKAC_SCHEDULES
                        : SKAC_MAX_CREDENTIALS + SKAC_MAX_KEYPADS;
        if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) > limit)
            return SKAC_CORRUPT;
        cJSON_ArrayForEach(item, list)
        {
            cJSON *edit = cJSON_Duplicate(item, true);
            if (!edit)
                return SKAC_CAPACITY;
            cJSON_DeleteItemFromObjectCaseSensitive(edit, "op");
            if (!cJSON_AddStringToObject(edit, "op", ops[i])) {
                cJSON_Delete(edit);
                return SKAC_CAPACITY;
            }
            uint32_t saved_id = 0;
            if (i == 0) {
                if (!number(edit, "id", UINT32_MAX - 1, &saved_id) || !saved_id) {
                    cJSON_Delete(edit);
                    return SKAC_CORRUPT;
                }
                cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(edit, "id"), 0);
                if(schema<3) {
                    const cJSON *kind=field(edit,"kind");
                    if(!cJSON_IsString(kind)) {cJSON_Delete(edit);return SKAC_CORRUPT;}
                    if(strcmp(kind->valuestring,"mqtt")) {
                        uint32_t output_index;
                        if(!number(edit,"output",SKAC_MAX_OUTPUTS-1,&output_index) || output_index>=s->hardware.output_count) {
                            cJSON_Delete(edit);return SKAC_CORRUPT;
                        }
                        const bool pulse=!strcmp(kind->valuestring,"pulse");
                        if(pulse && legacy_modes[output_index]!=1u) {cJSON_Delete(edit);return SKAC_CORRUPT;}
                        if((!pulse) && (strcmp(kind->valuestring,"on") && strcmp(kind->valuestring,"off"))) {cJSON_Delete(edit);return SKAC_CORRUPT;}
                        if(!pulse && legacy_modes[output_index]!=2u) {cJSON_Delete(edit);return SKAC_CORRUPT;}
                        cJSON *mapped=cJSON_CreateString(s->hardware.outputs[output_index].name);
                        if(!mapped) {cJSON_Delete(edit);return SKAC_CAPACITY;}
                        cJSON_ReplaceItemInObjectCaseSensitive(edit,"output",mapped);
                        cJSON_DeleteItemFromObjectCaseSensitive(edit,"pulse_ms");
                        if(pulse && !cJSON_AddNumberToObject(edit,"pulse_ms",legacy_durations[output_index])) {cJSON_Delete(edit);return SKAC_CAPACITY;}
                    }
                }
            }
            const char *error;
            const skac_result_t result = access_settings_edit(s, edit, &error);
            cJSON_Delete(edit);
            if (result != SKAC_OK)
                return SKAC_CORRUPT;
            if (i == 0)
                s->core.policy.actions[s->core.policy.action_count - 1].id = saved_id;
        }
    }
    // Credential exports include a display fallback for an unnamed Lock. Do
    // not turn that display text into a stored label during profile decoding.
    for (size_t i=0;i<s->device_count;i++)
        if (!text(cJSON_GetArrayItem(devices,(int)i),"lock_name",s->devices[i].lock_name,
                  sizeof(s->devices[i].lock_name),false)) return SKAC_CORRUPT;
    s->revision = revision;
    s->hardware.generation = generation;
    s->core.policy.hardware_generation = generation;
    return access_settings_validate(s);
}


skac_result_t access_settings_restore(const cJSON *root, skac_target_t target, access_settings_t *s)
{
    access_settings_init(s, target);
    const skac_result_t result = restore_profile(root, target, s);
    if (result != SKAC_OK)
        access_settings_release(s);
    return result;
}
