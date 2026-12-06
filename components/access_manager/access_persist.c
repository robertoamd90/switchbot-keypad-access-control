// SPDX-License-Identifier: GPL-3.0-only
// Versioned field-by-field wire format for the local access configuration blob.
#include "access_persist.h"
#include <string.h>

#define ACCESS_PERSIST_VERSION 6u
#define ACCESS_PERSIST_HEADER_SIZE 6u
#define ACCESS_PERSIST_CRC_SIZE 4u

// Worst-case SKAP wire sizes, independent of in-memory record alignment.
enum {
    PROFILE_FIXED_MAX = ACCESS_PERSIST_HEADER_SIZE + ACCESS_PERSIST_CRC_SIZE +
        4 + 1 + ACCESS_LABEL_SIZE + 8 + 8 + 8 + 4 + 6, // revision, board, roles, counts
    PROFILE_OUTPUT_MAX = 3 + SKAC_OUTPUT_NAME_SIZE,
    PROFILE_DEVICE_MAX = 8 + 4 + ACCESS_LABEL_SIZE,
    PROFILE_ACTION_PREFIX_MAX = 4 + 1 + 1 + 4 + 1 + 2 + ACCESS_LABEL_SIZE,
    PROFILE_MQTT_FIELDS_MAX = ACCESS_TOPIC_SIZE + ACCESS_PAYLOAD_SIZE,
    PROFILE_HTTP_FIELDS_FIXED = 1 + 2 + 3 * 2, // method, timeout, v4 lengths
    PROFILE_CREDENTIAL_MAX = 4 + 8 + 4 + 1 + 4 + 4 + 1 + 1 + 1 + SKAC_CREDENTIAL_LABEL_SIZE,
    PROFILE_RULE_MAX = 4 + 2 + 1 + 1 + 4 + 8 + 4 + 1 + SKAC_RULE_ACTIONS * 4 + 1,
    PROFILE_SCHEDULES_MAX = SKAC_SCHEDULES * (1 + SKAC_SCHEDULE_NAME_SIZE + SKAC_SCHEDULE_WINDOWS * 5),
    PROFILE_LEGACY_MAX = PROFILE_FIXED_MAX +
        SKAC_MAX_OUTPUTS * PROFILE_OUTPUT_MAX + SKAC_MAX_KEYPADS * PROFILE_DEVICE_MAX +
        SKAC_MAX_ACTIONS * (PROFILE_ACTION_PREFIX_MAX + PROFILE_MQTT_FIELDS_MAX) +
        SKAC_MAX_CREDENTIALS * PROFILE_CREDENTIAL_MAX + SKAC_MAX_RULES * PROFILE_RULE_MAX +
        PROFILE_SCHEDULES_MAX,
};
_Static_assert(PROFILE_LEGACY_MAX <= ACCESS_PERSIST_MAX, "SKAP must fit the legacy capacities");

access_persist_budget_t access_persist_budget(const access_settings_t *settings)
{
    access_persist_budget_t budget = {.reserved_bytes = PROFILE_LEGACY_MAX};
    if (!settings)
        return budget;
    for (size_t i = 0; i < settings->core.policy.action_count && i < SKAC_MAX_ACTIONS; i++) {
        if (settings->core.policy.actions[i].kind != SKAC_ACTION_HTTP)
            continue;
        const char *url, *headers, *body;
        access_http_unpack(&settings->actions[i], &url, &headers, &body);
        const size_t content = strlen(url) + strlen(headers) + strlen(body);
        budget.http_content_bytes += content;
        const size_t fields = PROFILE_HTTP_FIELDS_FIXED + content;
        if (fields > PROFILE_MQTT_FIELDS_MAX)
            budget.reserved_bytes += fields - PROFILE_MQTT_FIELDS_MAX;
    }
    return budget;
}

bool access_persist_admit(const access_settings_t *settings, access_persist_budget_t previous,
                          const char **error)
{
    const char *ignored = NULL;
    if (!error)
        error = &ignored;
    const access_persist_budget_t next = access_persist_budget(settings);
    if (next.http_content_bytes > ACCESS_HTTP_PROFILE_CONTENT_MAX &&
        next.http_content_bytes > previous.http_content_bytes) {
        *error = "HTTP actions exceed the 8192-byte combined content limit. Shorten or remove saved request details, including those on disabled actions.";
        return false;
    }
    if (next.reserved_bytes > ACCESS_PERSIST_MAX && next.reserved_bytes > previous.reserved_bytes) {
        *error = "This change exceeds the 24 KiB profile budget after reserving space for credentials, outputs and actions. Shorten or remove saved HTTP request details.";
        return false;
    }
    return true;
}

typedef struct {
    access_persist_write_fn write;
    access_persist_write_fn borrow;
    void *context;
    size_t position;
    uint32_t crc_state;
    bool ok;
    uint8_t version;
} writer_t;

typedef struct {
    access_persist_read_fn read;
    void *context;
    size_t size, position;
    uint32_t crc_state;
    bool ok;
} reader_t;

static uint32_t crc_update(uint32_t crc, const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return crc;
}

static bool write_bytes(writer_t *w, const void *data, size_t size)
{
    if (!w->ok || size > ACCESS_PERSIST_MAX - ACCESS_PERSIST_CRC_SIZE - w->position ||
        !w->write(w->context, data, size)) {
        w->ok = false;
        return false;
    }
    w->position += size;
    w->crc_state = crc_update(w->crc_state, data, size);
    return true;
}

static bool write_borrowed_bytes(writer_t *w, const void *data, size_t size)
{
    if (!w->ok || size > ACCESS_PERSIST_MAX - ACCESS_PERSIST_CRC_SIZE - w->position ||
        !(w->borrow ? w->borrow(w->context, data, size) : w->write(w->context, data, size))) {
        w->ok = false;
        return false;
    }
    w->position += size;
    w->crc_state = crc_update(w->crc_state, data, size);
    return true;
}

static void write_u8(writer_t *w, uint8_t value) { (void)write_bytes(w, &value, 1); }
static void write_u16(writer_t *w, uint16_t value)
{
    const uint8_t b[] = {(uint8_t)value, (uint8_t)(value >> 8)};
    (void)write_bytes(w, b, sizeof(b));
}
static void write_u32(writer_t *w, uint32_t value)
{
    const uint8_t b[] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                         (uint8_t)(value >> 24)};
    (void)write_bytes(w, b, sizeof(b));
}
static void write_u64(writer_t *w, uint64_t value)
{
    for (unsigned i = 0; i < 8; i++)
        write_u8(w, (uint8_t)(value >> (i * 8)));
}
static void write_bool(writer_t *w, bool value) { write_u8(w, value ? 1u : 0u); }
static void write_string(writer_t *w, const char *value, size_t capacity)
{
    const char *end = memchr(value, '\0', capacity);
    if (!end) {
        w->ok = false;
        return;
    }
    const size_t length = (size_t)(end - value);
    if (length > UINT8_MAX) {
        w->ok = false;
        return;
    }
    write_u8(w, (uint8_t)length);
    (void)write_bytes(w, value, length);
}
static void write_pin(writer_t *w, int8_t pin)
{
    if (pin < SKAC_GPIO_UNUSED || pin > 63) {
        w->ok = false;
        return;
    }
    write_u8(w, pin == SKAC_GPIO_UNUSED ? UINT8_MAX : (uint8_t)pin);
}

static bool read_bytes(reader_t *r, void *out, size_t size)
{
    if (!r->ok || size > r->size - r->position || !r->read(r->context, out, size)) {
        r->ok = false;
        return false;
    }
    r->position += size;
    r->crc_state = crc_update(r->crc_state, out, size);
    return true;
}
static uint8_t read_u8(reader_t *r)
{
    uint8_t v = 0;
    (void)read_bytes(r, &v, 1);
    return v;
}
static uint16_t read_u16(reader_t *r)
{
    const uint16_t a = read_u8(r), b = read_u8(r);
    return (uint16_t)(a | (uint16_t)(b << 8));
}
static uint32_t read_u32(reader_t *r)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; i++)
        value |= (uint32_t)read_u8(r) << (i * 8);
    return value;
}
static uint64_t read_u64(reader_t *r)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; i++)
        value |= (uint64_t)read_u8(r) << (i * 8);
    return value;
}
static bool read_bool(reader_t *r, bool *out)
{
    const uint8_t value = read_u8(r);
    if (!r->ok || value > 1) {
        r->ok = false;
        return false;
    }
    *out = value != 0;
    return true;
}
static bool read_string(reader_t *r, char *out, size_t capacity)
{
    const uint8_t length = read_u8(r);
    uint8_t value[UINT8_MAX];
    if (!r->ok || capacity == 0 || length >= capacity || !read_bytes(r, value, length) ||
        memchr(value, '\0', length)) {
        r->ok = false;
        return false;
    }
    memcpy(out, value, length);
    out[length] = '\0';
    return true;
}
static bool read_pin(reader_t *r, int8_t *out)
{
    const uint8_t value = read_u8(r);
    if (!r->ok || (value != UINT8_MAX && value > 63)) {
        r->ok = false;
        return false;
    }
    *out = value == UINT8_MAX ? SKAC_GPIO_UNUSED : (int8_t)value;
    return true;
}
static void write_action(writer_t *w, const skac_action_t *action,
                         const access_action_info_t *info, bool redact)
{
    write_u32(w, action->id);
    write_u8(w, (uint8_t)action->kind);
    write_u8(w, action->output_index);
    write_u32(w, action->pulse_ms);
    write_bool(w, action->disabled);
    write_u16(w, action->kind==SKAC_ACTION_HTTP?action->http_reference:action->mqtt_reference);
    write_string(w, info->name, sizeof(info->name));
    if(action->kind==SKAC_ACTION_HTTP) {
        write_u8(w,info->http.method);
        write_u16(w,info->http.timeout_ms);
        if(w->version >= 4u && !redact) {
            const char *url, *headers, *body;
            access_http_unpack(info, &url, &headers, &body);
            const size_t lengths[] = {strlen(url), strlen(headers), strlen(body)};
            for (size_t field = 0; field < 3; field++) {
                if (lengths[field] > UINT16_MAX) { w->ok = false; return; }
                write_u16(w, (uint16_t)lengths[field]);
            }
            if (info->http.is_external) {
                (void)write_borrowed_bytes(w, url, lengths[0]);
                (void)write_borrowed_bytes(w, headers, lengths[1]);
                (void)write_borrowed_bytes(w, body, lengths[2]);
            } else {
                (void)write_bytes(w, url, lengths[0]);
                (void)write_bytes(w, headers, lengths[1]);
                (void)write_bytes(w, body, lengths[2]);
            }
        } else if(redact) {
            write_u16(w, 0); write_u16(w, 0); write_u16(w, 0);
        } else {
            w->ok = false;
            return;
        }
    } else {
        write_string(w, info->topic, sizeof(info->topic));
        write_string(w, info->payload, sizeof(info->payload));
    }
}

bool access_persist_has_magic(const uint8_t *data, size_t size)
{
    return data && size >= ACCESS_PERSIST_HEADER_SIZE && !memcmp(data, "SKAP", 4);
}

static bool encode_stream(const access_settings_t *settings, access_persist_write_fn write,
                          access_persist_write_fn borrow, void *context, size_t *written, bool redact)
{
    if (written)
        *written = 0;
    if (!settings || !write || !written ||
        access_settings_validate(settings) != SKAC_OK)
        return false;
    writer_t w = {.write = write, .borrow = borrow, .context = context, .position = 0,
                  .crc_state = UINT32_MAX, .ok = true};
    const uint8_t magic[] = {'S', 'K', 'A', 'P'};
    (void)write_bytes(&w, magic, sizeof(magic));
    // One writer version (ADR-042). Older development versions stay readable
    // only through the existing decoder branches.
    w.version = ACCESS_PERSIST_VERSION;
    write_u8(&w, ACCESS_PERSIST_VERSION);
    write_u8(&w, (uint8_t)settings->hardware.target);

    write_u32(&w, settings->revision);
    write_bool(&w, settings->board.configured);
    write_string(&w, settings->board.name, sizeof(settings->board.name));
    write_u64(&w, settings->board.gpio);
    write_u64(&w, settings->board.reserved_gpio);
    write_u64(&w, settings->hardware.generation);
    write_pin(&w, settings->hardware.led_gpio);
    write_bool(&w, settings->hardware.led_active_low);
    write_pin(&w, settings->hardware.button_gpio);
    write_bool(&w, settings->hardware.button_active_low);

    write_u8(&w, settings->hardware.output_count);
    for (size_t i = 0; i < settings->hardware.output_count; i++) {
        const skac_output_t *output = &settings->hardware.outputs[i];
        write_pin(&w, output->gpio);
        write_bool(&w, output->active_low);
        write_bool(&w, output->disabled);
        write_string(&w, output->name, sizeof(output->name));
    }

    write_u8(&w, (uint8_t)settings->device_count);
    for (size_t i = 0; i < settings->device_count; i++) {
        const access_device_t *device = &settings->devices[i];
        write_u64(&w, device->id);
        write_u32(&w, device->generation);
        write_string(&w, device->lock_name, sizeof(device->lock_name));
    }

    write_u8(&w, settings->core.policy.action_count);
    for (size_t i = 0; i < settings->core.policy.action_count; i++)
        write_action(&w, &settings->core.policy.actions[i], &settings->actions[i],redact);

    write_u16(&w, settings->core.policy.credential_count);
    for (size_t i = 0; i < settings->core.policy.credential_count; i++) {
        const skac_credential_t *credential = &settings->core.policy.credentials[i];
        if (credential->key.pairing_generation > UINT32_MAX) {
            w.ok = false;
            break;
        }
        write_u32(&w, credential->id);
        write_u64(&w, credential->key.keypad);
        write_u32(&w, (uint32_t)credential->key.pairing_generation);
        write_u8(&w, (uint8_t)credential->key.method);
        write_u32(&w, credential->key.device_reference);
        write_u32(&w, credential->identity_id);
        write_bool(&w, credential->enabled);
        write_u8(&w, credential->schedule);
        write_bool(&w, credential->single_use);
        write_string(&w, credential->label, sizeof(credential->label));
    }

    write_u8(&w, settings->core.policy.rule_count);
    for (size_t i = 0; i < settings->core.policy.rule_count; i++) {
        const skac_rule_t *rule = &settings->core.policy.rules[i];
        if (rule->pairing_generation > UINT32_MAX) {
            w.ok = false;
            break;
        }
        write_u32(&w, rule->id);
        write_u16(&w, rule->priority);
        write_bool(&w, rule->enabled);
        write_u8(&w, rule->event_kind);
        write_u32(&w, rule->credential_id);
        write_u64(&w, rule->keypad);
        write_u32(&w, (uint32_t)rule->pairing_generation);
        write_u8(&w, rule->action_count);
        for (size_t j = 0; j < rule->action_count; j++)
            write_u32(&w, rule->action_ids[j]);
        write_u8(&w, rule->conditions);
    }
    for (size_t i = 0; i < SKAC_SCHEDULES; i++) {
        const skac_schedule_t *schedule = &settings->core.policy.schedules[i];
        write_u8(&w, schedule->window_count);
        if (!schedule->window_count)
            continue;
        write_string(&w, schedule->name, sizeof(schedule->name));
        for (size_t j = 0; j < schedule->window_count; j++) {
            write_u8(&w, schedule->windows[j].days);
            write_u16(&w, schedule->windows[j].start);
            write_u16(&w, schedule->windows[j].end);
        }
    }
    if (!w.ok || w.position + ACCESS_PERSIST_CRC_SIZE > ACCESS_PERSIST_MAX)
        return false;
    const uint32_t crc = ~w.crc_state;
    const uint8_t crc_bytes[] = {(uint8_t)crc, (uint8_t)(crc >> 8),
                                 (uint8_t)(crc >> 16), (uint8_t)(crc >> 24)};
    if (!write(context, crc_bytes, sizeof(crc_bytes)))
        return false;
    w.position += sizeof(crc_bytes);
    *written = w.position;
    return true;
}
bool access_persist_encode_stream(const access_settings_t *settings,access_persist_write_fn write,
                                  void *context,size_t *written)
{ return encode_stream(settings,write,NULL,context,written,false); }
bool access_persist_encode_borrowed(const access_settings_t *settings,access_persist_write_fn write,
                                    access_persist_write_fn borrow,void *context,size_t *written)
{ return encode_stream(settings,write,borrow,context,written,false); }
bool access_persist_export_stream(const access_settings_t *settings,access_persist_write_fn write,
                                  void *context,size_t *written)
{ return encode_stream(settings,write,NULL,context,written,true); }

typedef struct {
    uint8_t *data;
    size_t capacity, position;
} memory_writer_t;
static bool memory_write(void *context, const uint8_t *data, size_t size)
{
    memory_writer_t *memory = context;
    if (size > memory->capacity - memory->position)
        return false;
    memcpy(memory->data + memory->position, data, size);
    memory->position += size;
    return true;
}
bool access_persist_encode(const access_settings_t *settings, uint8_t *out, size_t capacity,
                           size_t *written)
{
    if (written)
        *written = 0;
    if (!out || !written || capacity > ACCESS_PERSIST_MAX ||
        capacity < ACCESS_PERSIST_HEADER_SIZE + ACCESS_PERSIST_CRC_SIZE)
        return false;
    memory_writer_t memory = {.data = out, .capacity = capacity, .position = 0};
    return access_persist_encode_stream(settings, memory_write, &memory, written);
}

static bool decode_stream_internal(size_t size, skac_target_t target, access_persist_read_fn read,
                                   void *context, access_settings_t *settings,
                                   access_http_data_t *const pins[SKAC_MAX_ACTIONS])
{
    if (!read || !settings || size < ACCESS_PERSIST_HEADER_SIZE + ACCESS_PERSIST_CRC_SIZE ||
        size > ACCESS_PERSIST_MAX)
        return false;
    reader_t r = {.read = read, .context = context,
                  .size = size - ACCESS_PERSIST_CRC_SIZE, .position = 0,
                  .crc_state = UINT32_MAX, .ok = true};
    uint8_t magic[4];
    (void)read_bytes(&r, magic, sizeof(magic));
    const uint8_t version = read_u8(&r), encoded_target = read_u8(&r);
    if (!r.ok || memcmp(magic, "SKAP", sizeof(magic)) ||
        version < 1u || version > ACCESS_PERSIST_VERSION ||
        encoded_target != (uint8_t)target ||
        !skac_target_supported(target))
        return false;
    const size_t data_end = size - ACCESS_PERSIST_CRC_SIZE;
    settings->revision = read_u32(&r);
    if (!read_bool(&r, &settings->board.configured) ||
        !read_string(&r, settings->board.name, sizeof(settings->board.name)))
        return false;
    settings->board.gpio = read_u64(&r);
    settings->board.reserved_gpio = read_u64(&r);
    settings->hardware.generation = read_u64(&r);
    settings->core.policy.hardware_generation = settings->hardware.generation;
    if (!read_pin(&r, &settings->hardware.led_gpio) ||
        !read_bool(&r, &settings->hardware.led_active_low) ||
        !read_pin(&r, &settings->hardware.button_gpio) ||
        !read_bool(&r, &settings->hardware.button_active_low))
        return false;

    settings->hardware.output_count = read_u8(&r);
    if (!r.ok || settings->hardware.output_count > SKAC_MAX_OUTPUTS)
        return false;
    settings->core.policy.output_count = settings->hardware.output_count;
    uint8_t legacy_modes[SKAC_MAX_OUTPUTS]={0};
    uint32_t legacy_durations[SKAC_MAX_OUTPUTS]={0};
    for (size_t i = 0; i < settings->hardware.output_count; i++) {
        skac_output_t *output = &settings->hardware.outputs[i];
        if (!read_pin(&r, &output->gpio) || !read_bool(&r, &output->active_low) ||
            !read_bool(&r, &output->disabled))
            return false;
        if(version==1u) {
            legacy_modes[i]=read_u8(&r);
            legacy_durations[i]=read_u32(&r);
            if((legacy_modes[i]!=1u && legacy_modes[i]!=2u) ||
               (legacy_modes[i]==1u && (!legacy_durations[i] || legacy_durations[i]>SKAC_PULSE_MAX_MS)) ||
               (legacy_modes[i]==2u && legacy_durations[i]))return false;
        }
        if (!read_string(&r, output->name, sizeof(output->name)))
            return false;
    }

    settings->device_count = read_u8(&r);
    if (!r.ok || settings->device_count > SKAC_MAX_KEYPADS)
        return false;
    for (size_t i = 0; i < settings->device_count; i++) {
        access_device_t *device = &settings->devices[i];
        device->id = read_u64(&r);
        device->generation = read_u32(&r);
        if (!read_string(&r, device->lock_name, sizeof(device->lock_name)))
            return false;
    }

    settings->core.policy.action_count = read_u8(&r);
    if (!r.ok || settings->core.policy.action_count > SKAC_MAX_ACTIONS)
        return false;
    for (size_t i = 0; i < settings->core.policy.action_count; i++) {
        skac_action_t *action = &settings->core.policy.actions[i];
        access_action_info_t *info = &settings->actions[i];
        action->id = read_u32(&r);
        action->kind = (skac_action_kind_t)read_u8(&r);
        action->output_index = read_u8(&r);
        if (version < 3u && (action->kind == SKAC_ACTION_HTTP ||
                             (action->kind == SKAC_ACTION_MQTT && action->output_index)))
            return false;
        if (version < 5u) {
            if (action->kind == SKAC_ACTION_MQTT) {
                if (action->output_index > 1u) return false;
                // Legacy v3/v4 stored the obsolete MQTT expand opt-in here; decode as default Text mode.
                action->escape_mode = SKAC_ESCAPE_TEXT;
            } else if (action->kind == SKAC_ACTION_HTTP) {
                if (action->output_index != 0u) return false;
                action->escape_mode = SKAC_ESCAPE_TEXT;
            }
        } else if ((action->kind == SKAC_ACTION_MQTT || action->kind == SKAC_ACTION_HTTP) &&
                   action->escape_mode > SKAC_ESCAPE_JSON) {
            return false;
        }
        if(version>=2u)action->pulse_ms=read_u32(&r);
        if (!read_bool(&r, &action->disabled))
            return false;
        if(version==1u && action->kind!=SKAC_ACTION_MQTT) {
            if(action->output_index>=settings->hardware.output_count)return false;
            if(action->kind==SKAC_ACTION_PULSE) {
                if(legacy_modes[action->output_index]!=1u)return false;
                action->pulse_ms=legacy_durations[action->output_index];
            } else if(action->kind==SKAC_ACTION_SET_ACTIVE || action->kind==SKAC_ACTION_SET_INACTIVE) {
                if(legacy_modes[action->output_index]!=2u)return false;
            } else return false;
        }
        action->mqtt_reference = read_u16(&r);
        if (!read_string(&r, info->name, sizeof(info->name)))
            return false;
        if(version>=4u && action->kind==SKAC_ACTION_HTTP) {
            info->http.method=read_u8(&r);
            info->http.timeout_ms=read_u16(&r);
            uint16_t lengths[3];
            for (size_t field = 0; field < 3; field++) lengths[field] = read_u16(&r);
            if (!r.ok || lengths[0] > ACCESS_HTTP_URL_MAX ||
                lengths[1] > ACCESS_HTTP_HEADERS_MAX || lengths[2] > ACCESS_HTTP_BODY_MAX ||
                (size_t)lengths[0] + lengths[1] + lengths[2] > ACCESS_HTTP_CONTENT_MAX)
                return false;
            if (pins && !pins[i] && (size_t)lengths[0] + lengths[1] + lengths[2] > ACCESS_HTTP_INLINE_MAX)
                return false;
            if (pins && pins[i]) {
                access_http_data_t *pin = pins[i];
                if (memcmp(pin->lengths, lengths, sizeof(lengths))) return false;
                const char *strings = pin->strings;
                uint8_t scratch[64];
                for (size_t field = 0; field < 3; field++) {
                    size_t remaining = lengths[field];
                    while (remaining) {
                        size_t chunk = remaining < sizeof(scratch) ? remaining : sizeof(scratch);
                        if (!read_bytes(&r, scratch, chunk) || memcmp(scratch, strings, chunk)) return false;
                        strings += chunk;
                        remaining -= chunk;
                    }
                    strings++;
                }
                info->http.is_external = true;
                info->http.external = pin;
                access_http_retain(info);
                if (!access_http_storage_valid(info)) return false;
            } else {
                if (!access_http_storage_init(info, lengths)) return false;
                char *strings = access_http_storage(info);
                for (size_t field = 0; field < 3; field++) {
                    if (!read_bytes(&r, strings, lengths[field]) || memchr(strings, 0, lengths[field])) return false;
                    strings[lengths[field]] = 0;
                    strings += lengths[field] + 1u;
                }
                if (lengths[0] || lengths[1] || lengths[2]) {
                    if (!access_http_storage_valid(info)) return false;
                }
            }
            if (!lengths[0] && !lengths[1] && !lengths[2]) action->disabled = true;
        } else if(version==3u && action->kind==SKAC_ACTION_HTTP) {
            info->http.method=read_u8(&r);
            info->http.timeout_ms=read_u16(&r);
            if(!read_bytes(&r,(uint8_t *)info->http.data,sizeof(info->http.data)))return false;
            if(!info->http.data[0])action->disabled=true;
        } else if(!read_string(&r, info->topic, sizeof(info->topic)) ||
                  !read_string(&r, info->payload, sizeof(info->payload)))return false;
    }

    settings->core.policy.credential_count = read_u16(&r);
    if (!r.ok || settings->core.policy.credential_count > SKAC_MAX_CREDENTIALS)
        return false;
    for (size_t i = 0; i < settings->core.policy.credential_count; i++) {
        skac_credential_t *credential = &settings->core.policy.credentials[i];
        credential->id = read_u32(&r);
        credential->key.keypad = read_u64(&r);
        credential->key.pairing_generation = read_u32(&r);
        credential->key.method = (skac_method_t)read_u8(&r);
        credential->key.device_reference = read_u32(&r);
        credential->identity_id = read_u32(&r);
        if (!read_bool(&r, &credential->enabled))
            return false;
        if (version >= 6u) {
            credential->schedule = read_u8(&r);
            if (!read_bool(&r, &credential->single_use))
                return false;
        }
        if (!read_string(&r, credential->label, sizeof(credential->label)))
            return false;
    }

    settings->core.policy.rule_count = read_u8(&r);
    if (!r.ok || settings->core.policy.rule_count > SKAC_MAX_RULES)
        return false;
    for (size_t i = 0; i < settings->core.policy.rule_count; i++) {
        skac_rule_t *rule = &settings->core.policy.rules[i];
        rule->id = read_u32(&r);
        rule->priority = read_u16(&r);
        if (!read_bool(&r, &rule->enabled))
            return false;
        rule->event_kind = read_u8(&r);
        rule->credential_id = read_u32(&r);
        rule->keypad = read_u64(&r);
        rule->pairing_generation = read_u32(&r);
        rule->action_count = read_u8(&r);
        if (!r.ok || rule->action_count > SKAC_RULE_ACTIONS)
            return false;
        for (size_t j = 0; j < rule->action_count; j++)
            rule->action_ids[j] = read_u32(&r);
        if (version >= 6u)
            rule->conditions = read_u8(&r);
    }
    for (size_t i = 0; version >= 6u && i < SKAC_SCHEDULES; i++) {
        skac_schedule_t *schedule = &settings->core.policy.schedules[i];
        schedule->window_count = read_u8(&r);
        if (!r.ok || schedule->window_count > SKAC_SCHEDULE_WINDOWS)
            return false;
        if (schedule->window_count &&
            !read_string(&r, schedule->name, sizeof(schedule->name)))
            return false;
        for (size_t j = 0; j < schedule->window_count; j++) {
            schedule->windows[j].days = read_u8(&r);
            schedule->windows[j].start = read_u16(&r);
            schedule->windows[j].end = read_u16(&r);
        }
    }
    uint8_t crc_bytes[ACCESS_PERSIST_CRC_SIZE];
    if (!r.ok || r.position != data_end || !read(context, crc_bytes, sizeof(crc_bytes)))
        return false;
    const uint32_t expected_crc = (uint32_t)crc_bytes[0] | (uint32_t)crc_bytes[1] << 8 |
                                  (uint32_t)crc_bytes[2] << 16 | (uint32_t)crc_bytes[3] << 24;
    if (~r.crc_state != expected_crc)
        return false;
    if (access_settings_validate(settings) != SKAC_OK)
        return false;
    return true;
}

static bool decode_profile(size_t size, skac_target_t target, access_persist_read_fn read,
                           void *context, access_settings_t *settings,
                           access_http_data_t *const pins[SKAC_MAX_ACTIONS])
{
    if (!settings) return false;
    access_settings_init(settings, target);
    if (decode_stream_internal(size,target,read,context,settings,pins)) return true;
    access_settings_release(settings);
    return false;
}

bool access_persist_decode_stream(size_t size, skac_target_t target, access_persist_read_fn read,
                                  void *context, access_settings_t *settings)
{
    return decode_profile(size, target, read, context, settings, NULL);
}

bool access_persist_decode_pinned(size_t size, skac_target_t target, access_persist_read_fn read,
                                  void *context, access_settings_t *settings,
                                  access_http_data_t *const pins[SKAC_MAX_ACTIONS])
{
    return decode_profile(size, target, pins ? read : NULL, context, settings, pins);
}

typedef struct {
    const uint8_t *data;
    size_t size, position;
} memory_reader_t;
static bool memory_read(void *context, uint8_t *data, size_t size)
{
    memory_reader_t *memory = context;
    if (size > memory->size - memory->position)
        return false;
    memcpy(data, memory->data + memory->position, size);
    memory->position += size;
    return true;
}
bool access_persist_decode(const uint8_t *data, size_t size, skac_target_t target,
                           access_settings_t *settings)
{
    memory_reader_t memory = {.data = data, .size = size, .position = 0};
    return decode_profile(size, target, data ? memory_read : NULL, &memory, settings, NULL);
}
