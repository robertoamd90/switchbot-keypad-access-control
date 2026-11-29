// SPDX-License-Identifier: GPL-3.0-only
// Bounded runtime policy and maximal public synthetic access snapshot.
#include "access_runtime_policy.h"
#include "access_persist.h"
#include "access_settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fill(char *out, size_t capacity, char ch)
{
    assert(capacity > 1);
    memset(out, ch, capacity - 1);
    out[capacity - 1] = '\0';
}

typedef struct {
    const uint8_t *data;
    size_t size, position;
} chunked_reader_t;
static bool read_chunked(void *context, uint8_t *out, size_t size)
{
    chunked_reader_t *reader = context;
    if (size > reader->size - reader->position)
        return false;
    while (size) {
        const size_t within = reader->position % 2048u;
        size_t count = 2048u - within;
        if (count > size)
            count = size;
        memcpy(out, reader->data + reader->position, count);
        reader->position += count;
        out += count;
        size -= count;
    }
    return true;
}

static size_t skip_string(const uint8_t *data, size_t offset)
{
    return offset + 1u + data[offset];
}

static void compact_selector_offsets(const uint8_t *data, size_t *credential_id,
                                     size_t *first_rule_id, size_t *first_lock_rule_id,
                                     size_t *first_mqtt_reference)
{
    size_t offset = 6u + 4u + 1u; // header, revision, board-present
    offset = skip_string(data, offset);
    offset += 8u + 8u + 8u + 4u;
    const size_t outputs = data[offset++];
    for (size_t i = 0; i < outputs; ++i) {
        offset += 1u + 1u + 1u;
        offset = skip_string(data, offset);
    }
    const size_t devices = data[offset++];
    for (size_t i = 0; i < devices; ++i) {
        offset += 8u + 4u;
        offset = skip_string(data, offset);
    }
    const size_t actions = data[offset++];
    *first_mqtt_reference = offset + 11u;
    for (size_t i = 0; i < actions; ++i) {
        offset += 4u + 1u + 1u + 4u + 1u + 2u;
        offset = skip_string(data, offset);
        offset = skip_string(data, offset);
        offset = skip_string(data, offset);
    }
    const size_t credentials = (size_t)data[offset] | ((size_t)data[offset + 1u] << 8);
    offset += 2u;
    *credential_id = offset;
    for (size_t i = 0; i < credentials; ++i) {
        offset += 4u + 8u + 4u + 1u + 4u + 4u + 1u;
        offset = skip_string(data, offset);
    }
    const size_t rules = data[offset++];
    *first_rule_id = offset;
    *first_lock_rule_id = 0;
    for (size_t i = 0; i < rules; ++i) {
        if (data[offset + 7u] == SKAC_EVENT_LOCK && !*first_lock_rule_id)
            *first_lock_rule_id = offset;
        const size_t action_count = data[offset + 24u];
        offset += 25u + action_count * 4u;
    }
    assert(*credential_id && *first_rule_id && *first_lock_rule_id);
}

static void refresh_compact_crc(uint8_t *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size - 4u; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    crc = ~crc;
    for (unsigned i = 0; i < 4; ++i)
        data[size - 4u + i] = (uint8_t)(crc >> (i * 8u));
}

static void write_u32_le(uint8_t *data, size_t offset, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        data[offset + i] = (uint8_t)(value >> (i * 8u));
}

typedef struct {uint8_t bytes[512];size_t used;} compact_v1_writer_t;
static void v1_u8(compact_v1_writer_t *w,uint8_t value){w->bytes[w->used++]=value;}
static void v1_u16(compact_v1_writer_t *w,uint16_t value){v1_u8(w,(uint8_t)value);v1_u8(w,(uint8_t)(value>>8));}
static void v1_u32(compact_v1_writer_t *w,uint32_t value){for(unsigned i=0;i<4;i++)v1_u8(w,(uint8_t)(value>>(i*8u)));}
static void v1_u64(compact_v1_writer_t *w,uint64_t value){for(unsigned i=0;i<8;i++)v1_u8(w,(uint8_t)(value>>(i*8u)));}
static void v1_string(compact_v1_writer_t *w,const char *text){const size_t n=strlen(text);assert(n<255);v1_u8(w,(uint8_t)n);memcpy(w->bytes+w->used,text,n);w->used+=n;}
static size_t make_compact_v1(uint8_t *out)
{
    compact_v1_writer_t w={0};memcpy(w.bytes,"SKAP",4);w.used=4;v1_u8(&w,1);v1_u8(&w,SKAC_TARGET_ESP32C3);
    v1_u32(&w,4);v1_u8(&w,1);v1_string(&w,"Legacy board");
    v1_u64(&w,(UINT64_C(1)<<3)|(UINT64_C(1)<<4));v1_u64(&w,0);v1_u64(&w,7);
    v1_u8(&w,UINT8_MAX);v1_u8(&w,0);v1_u8(&w,UINT8_MAX);v1_u8(&w,0);
    v1_u8(&w,2);
    v1_u8(&w,3);v1_u8(&w,0);v1_u8(&w,0);v1_u8(&w,1);v1_u32(&w,275);v1_string(&w,"Fast");
    v1_u8(&w,4);v1_u8(&w,1);v1_u8(&w,0);v1_u8(&w,1);v1_u32(&w,1875);v1_string(&w,"Slow");
    v1_u8(&w,0);v1_u8(&w,2);
    v1_u32(&w,10);v1_u8(&w,SKAC_ACTION_PULSE);v1_u8(&w,0);v1_u8(&w,0);v1_u16(&w,0);
    v1_string(&w,"Fast action");v1_string(&w,"");v1_string(&w,"");
    v1_u32(&w,11);v1_u8(&w,SKAC_ACTION_PULSE);v1_u8(&w,1);v1_u8(&w,0);v1_u16(&w,0);
    v1_string(&w,"Slow action");v1_string(&w,"");v1_string(&w,"");
    v1_u16(&w,0);v1_u8(&w,0);memset(w.bytes+w.used,0,4);w.used+=4;
    refresh_compact_crc(w.bytes,w.used);memcpy(out,w.bytes,w.used);return w.used;
}

static void test_compact_v1_migration(void)
{
    uint8_t bytes[512];const size_t size=make_compact_v1(bytes);access_settings_t settings;
    assert(access_persist_decode(bytes,size,SKAC_TARGET_ESP32C3,&settings));
    assert(settings.hardware.output_count==2 && settings.core.policy.action_count==2);
    assert(settings.core.policy.actions[0].pulse_ms==275 && settings.core.policy.actions[1].pulse_ms==1875);
    assert(access_settings_validate(&settings)==SKAC_OK);
    bytes[4]=2;refresh_compact_crc(bytes,size); // v2 does not contain old output mode fields.
    assert(!access_persist_decode(bytes,size,SKAC_TARGET_ESP32C3,&settings));
}

static void test_event_age(void)
{
    assert(access_event_is_fresh(1000, 1000));
    assert(access_event_is_fresh(1000, 3000));
    assert(!access_event_is_fresh(1000, 3001));
    assert(!access_event_is_fresh(1001, 1000));
    assert(access_mqtt_publication_is_valid(1000, 3000, 9, 9, true));
    assert(!access_mqtt_publication_is_valid(1000, 3001, 9, 9, true));
    assert(!access_mqtt_publication_is_valid(1000, 1001, 8, 9, true));
    assert(!access_mqtt_publication_is_valid(1000, 1001, 9, 9, false));
    assert(!access_mqtt_publication_is_valid(1001, 1000, 9, 9, true));
}

static void test_maximum_access_snapshot(void)
{
    access_settings_t settings;
    access_settings_init(&settings, SKAC_TARGET_ESP32C3);
    settings.board.configured = true;
    fill(settings.board.name, sizeof(settings.board.name), 'B');
    settings.board.gpio = UINT64_C(0xff) | (UINT64_C(1) << 23);
    settings.hardware.led_gpio = 23;
    settings.hardware.led_active_low = true;
    settings.hardware.button_gpio = SKAC_GPIO_UNUSED;
    settings.hardware.output_count = SKAC_MAX_OUTPUTS;
    settings.core.policy.output_count = SKAC_MAX_OUTPUTS;
    for (size_t i = 0; i < SKAC_MAX_OUTPUTS; i++) {
        settings.hardware.outputs[i] = (skac_output_t){
            .gpio = (int8_t)i,
        };
        fill(settings.hardware.outputs[i].name, sizeof(settings.hardware.outputs[i].name), 'O');
        settings.hardware.outputs[i].name[SKAC_OUTPUT_NAME_SIZE - 2u] = (char)('0' + i);
    }
    settings.hardware.outputs[0].disabled = true;
    settings.device_count = SKAC_MAX_KEYPADS;
    for (size_t i = 0; i < settings.device_count; i++) {
        settings.devices[i].id = UINT64_C(0xc00000000001) + i;
        settings.devices[i].generation = (uint32_t)i + 1u;
        fill(settings.devices[i].lock_name, sizeof(settings.devices[i].lock_name), 'L');
    }

    settings.core.policy.action_count = SKAC_MAX_ACTIONS;
    for (size_t i = 0; i < SKAC_MAX_ACTIONS; i++) {
        settings.core.policy.actions[i] = (skac_action_t){
            .id = (uint32_t)i + 1u,
            .kind = SKAC_ACTION_MQTT,
            .mqtt_reference = (uint16_t)i + 1u,
        };
        fill(settings.actions[i].name, sizeof(settings.actions[i].name), 'A');
        fill(settings.actions[i].topic, sizeof(settings.actions[i].topic), 't');
        fill(settings.actions[i].payload, sizeof(settings.actions[i].payload), 'p');
    }
    settings.core.policy.actions[0].kind=SKAC_ACTION_PULSE;
    settings.core.policy.actions[0].output_index=0;
    settings.core.policy.actions[0].mqtt_reference=0;
    settings.core.policy.actions[0].pulse_ms=325;
    settings.core.policy.actions[1].kind=SKAC_ACTION_TOGGLE;
    settings.core.policy.actions[1].output_index=1;
    settings.core.policy.actions[1].mqtt_reference=0;
    settings.core.policy.actions[SKAC_MAX_ACTIONS - 1u].disabled = true;

    settings.core.policy.credential_count = SKAC_MAX_CREDENTIALS;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++) {
        const size_t device = i / (SKAC_MAX_CREDENTIALS / SKAC_MAX_KEYPADS);
        const uint32_t reference = (uint32_t)(i % SKAC_MAX_ACTIONS);
        settings.core.policy.credentials[i] = (skac_credential_t){
            .id = (uint32_t)i + 1u,
            .key = {settings.devices[device].id, settings.devices[device].generation,
                    SKAC_METHOD_PIN, reference},
            .enabled = true,
        };
        fill(settings.core.policy.credentials[i].label,
             sizeof(settings.core.policy.credentials[i].label), 'C');
    }

    settings.core.policy.rule_count = SKAC_MAX_RULES;
    for (size_t i = 0; i < SKAC_MAX_CREDENTIALS; i++) {
        skac_rule_t *rule = &settings.core.policy.rules[i];
        rule->id = (uint32_t)i + 1u;
        rule->priority = UINT16_MAX;
        rule->enabled = true;
        rule->event_kind = SKAC_EVENT_CREDENTIAL;
        rule->credential_id = (uint32_t)i + 1u;
        rule->action_count = SKAC_RULE_ACTIONS;
        for (size_t j = 0; j < SKAC_RULE_ACTIONS; j++)
            rule->action_ids[j] = (uint32_t)((i + j) % SKAC_MAX_ACTIONS) + 1u;
    }
    for (size_t i = 0; i < SKAC_MAX_KEYPADS; i++) {
        skac_rule_t *rule = &settings.core.policy.rules[SKAC_MAX_CREDENTIALS + i];
        rule->id = UINT32_C(0x80000000) + (uint32_t)i;
        rule->priority = UINT16_MAX;
        rule->enabled = true;
        rule->event_kind = SKAC_EVENT_LOCK;
        rule->keypad = settings.devices[i].id;
        rule->pairing_generation = settings.devices[i].generation;
        rule->action_count = SKAC_RULE_ACTIONS;
        for (size_t j = 0; j < SKAC_RULE_ACTIONS; j++)
            rule->action_ids[j] = (uint32_t)((i + j) % SKAC_MAX_ACTIONS) + 1u;
    }

    assert(access_settings_validate(&settings) == SKAC_OK);
    // The facade's public selectors are compact: credential rules use the
    // credential ID, Lock rules use the keypad's current slot, and MQTT
    // references use the one-based action table position.
    access_settings_t malformed = settings;
    malformed.core.policy.rules[0].id = UINT32_C(0x70000000);
    assert(access_settings_validate(&malformed) != SKAC_OK);
    malformed = settings;
    malformed.core.policy.rules[SKAC_MAX_CREDENTIALS].id = UINT32_C(0x80000001);
    malformed.core.policy.rules[SKAC_MAX_CREDENTIALS + 1u].id = UINT32_C(0x80000000);
    assert(access_settings_validate(&malformed) != SKAC_OK);
    malformed = settings;
    malformed.core.policy.credentials[0].id = UINT32_C(0x80000010);
    malformed.core.policy.rules[0].id = UINT32_C(0x80000010);
    malformed.core.policy.rules[0].credential_id = UINT32_C(0x80000010);
    assert(access_settings_validate(&malformed) != SKAC_OK);
    malformed = settings;
    malformed.core.policy.actions[0].mqtt_reference = 2;
    assert(access_settings_validate(&malformed) != SKAC_OK);
    malformed = settings;
    malformed.actions[0].name[0] = (char)0xff;
    assert(access_settings_validate(&malformed) != SKAC_OK);
    malformed = settings;
    malformed.devices[0].lock_name[0] = (char)0xff;
    assert(access_settings_validate(&malformed) != SKAC_OK);
    assert(access_settings_validate(&settings) == SKAC_OK); // The canonical facade shape remains accepted.
    cJSON *json = access_settings_export(&settings);
    assert(json);
    char *wire = cJSON_PrintUnformatted(json);
    assert(wire);
    const size_t serialized_bytes = strlen(wire) + 1u;
    uint8_t compact[ACCESS_PERSIST_MAX];
    size_t compact_bytes = 0;
    assert(access_persist_encode(&settings, compact, sizeof(compact), &compact_bytes));
    assert(compact_bytes < ACCESS_PERSIST_MAX);
    access_settings_t restored;
    memset(&restored, 0xa5, sizeof(restored));
    assert(access_persist_decode(compact, compact_bytes, SKAC_TARGET_ESP32C3, &restored));
    assert(restored.revision == settings.revision &&
           restored.core.policy.credential_count == SKAC_MAX_CREDENTIALS &&
           restored.core.policy.rule_count == SKAC_MAX_RULES &&
           restored.core.policy.action_count == SKAC_MAX_ACTIONS &&
           restored.hardware.output_count == SKAC_MAX_OUTPUTS &&
           restored.hardware.led_gpio == settings.hardware.led_gpio &&
           restored.hardware.led_active_low == settings.hardware.led_active_low &&
           restored.hardware.button_gpio == settings.hardware.button_gpio &&
           restored.hardware.button_active_low == settings.hardware.button_active_low &&
           restored.hardware.outputs[0].disabled &&
           restored.device_count == SKAC_MAX_KEYPADS &&
           restored.core.policy.actions[31].id == settings.core.policy.actions[31].id &&
           restored.core.policy.actions[31].disabled == settings.core.policy.actions[31].disabled &&
           restored.core.policy.actions[0].pulse_ms==325 &&
           restored.core.policy.actions[1].kind==SKAC_ACTION_TOGGLE &&
           !strcmp(restored.actions[31].payload, settings.actions[31].payload));
    chunked_reader_t chunked = {.data = compact, .size = compact_bytes};
    access_settings_t streamed;
    assert(access_persist_decode_stream(compact_bytes, SKAC_TARGET_ESP32C3,
                                        read_chunked, &chunked, &streamed));
    assert(chunked.position == compact_bytes && streamed.revision == settings.revision &&
           streamed.core.policy.rule_count == SKAC_MAX_RULES);
    // Correct CRC does not make a profile representable by the native facade.
    size_t credential_offset, rule_offset, lock_offset, mqtt_offset;
    compact_selector_offsets(compact, &credential_offset, &rule_offset, &lock_offset, &mqtt_offset);
    uint8_t malformed_compact[ACCESS_PERSIST_MAX];
    memcpy(malformed_compact, compact, compact_bytes);
    write_u32_le(malformed_compact, rule_offset, UINT32_C(0x70000000));
    refresh_compact_crc(malformed_compact, compact_bytes);
    assert(!access_persist_decode(malformed_compact, compact_bytes, SKAC_TARGET_ESP32C3, &restored));
    memcpy(malformed_compact, compact, compact_bytes);
    write_u32_le(malformed_compact, lock_offset, UINT32_C(0x70000001));
    refresh_compact_crc(malformed_compact, compact_bytes);
    assert(!access_persist_decode(malformed_compact, compact_bytes, SKAC_TARGET_ESP32C3, &restored));
    memcpy(malformed_compact, compact, compact_bytes);
    write_u32_le(malformed_compact, credential_offset, UINT32_C(0x80000010));
    write_u32_le(malformed_compact, rule_offset, UINT32_C(0x80000010));
    write_u32_le(malformed_compact, rule_offset + 8u, UINT32_C(0x80000010));
    refresh_compact_crc(malformed_compact, compact_bytes);
    assert(!access_persist_decode(malformed_compact, compact_bytes, SKAC_TARGET_ESP32C3, &restored));
    memcpy(malformed_compact, compact, compact_bytes);
    malformed_compact[mqtt_offset] = 2u; malformed_compact[mqtt_offset + 1u] = 0;
    refresh_compact_crc(malformed_compact, compact_bytes);
    assert(!access_persist_decode(malformed_compact, compact_bytes, SKAC_TARGET_ESP32C3, &restored));
    assert(!access_persist_decode(compact, compact_bytes, SKAC_TARGET_ESP32, &restored));
    compact[compact_bytes - 1] ^= 1;
    assert(!access_persist_decode(compact, compact_bytes, SKAC_TARGET_ESP32C3, &restored));
    compact[compact_bytes - 1] ^= 1;
    assert(!access_persist_decode(compact, compact_bytes - 1, SKAC_TARGET_ESP32C3, &restored));
    printf("maximum synthetic access settings: %zu serialized bytes (limit %u); %u credentials, %u rules, %u actions, %u outputs, %u keypads\n",
           serialized_bytes, (unsigned)ACCESS_STATE_MAX, (unsigned)SKAC_MAX_CREDENTIALS,
           (unsigned)SKAC_MAX_RULES, (unsigned)SKAC_MAX_ACTIONS, (unsigned)SKAC_MAX_OUTPUTS,
           (unsigned)SKAC_MAX_KEYPADS);
    printf("maximum compact access profile: %zu bytes (limit %u)\n",
           compact_bytes, (unsigned)ACCESS_PERSIST_MAX);
    cJSON_free(wire);
    cJSON_Delete(json);
}

int main(void)
{
    test_event_age();
    test_compact_v1_migration();
    test_maximum_access_snapshot();
    return 0;
}
