// SPDX-License-Identifier: GPL-3.0-only
#include "skac_config.h"
#include <string.h>

bool skac_target_supported(skac_target_t target)
{
    return skac_target_name(target) != NULL;
}
const char *skac_target_name(skac_target_t target)
{
    switch (target) {
    case SKAC_TARGET_ESP32: return "esp32";
    case SKAC_TARGET_ESP32C3: return "esp32c3";
    case SKAC_TARGET_ESP32S3: return "esp32s3";
    case SKAC_TARGET_ESP32C6: return "esp32c6";
    case SKAC_TARGET_ESP32C5: return "esp32c5";
    default: return NULL;
    }
}
bool skac_target_parse(const char *name, skac_target_t *target)
{
    if (!name || !target) return false;
    for (skac_target_t candidate = SKAC_TARGET_ESP32;
         candidate <= SKAC_TARGET_ESP32C5; candidate++) {
        if (strcmp(name, skac_target_name(candidate)) == 0) {
            *target = candidate;
            return true;
        }
    }
    return false;
}
static bool valid_pin(int pin) { return pin >= -1 && pin < 64; }
static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}
static uint32_t get32(const uint8_t *p)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; ++i) v |= (uint32_t)p[i] << (8u * i);
    return v;
}
static void put64(uint8_t *p, uint64_t v)
{
    for (unsigned i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8u * i));
}
static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < 8; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}
uint32_t skac_crc32(const uint8_t *p, size_t length)
{
    uint32_t crc = UINT32_MAX;
    if (!p && length) return 0;
    for (size_t i = 0; i < length; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
void skac_config_defaults(skac_target_t target, skac_config_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->target = target;
    out->led_gpio = SKAC_GPIO_UNUSED;
    out->button_gpio = SKAC_GPIO_UNUSED;
}
bool skac_label_valid(const char *text,size_t capacity)
{
    if(!text)return false;
    const unsigned char *p=(const unsigned char *)text,*end=memchr(text,0,capacity);
    if(!end||p==end)return false;
    while(p<end){
        unsigned value=*p++,count=0,minimum=0;
        if(value<0x80){if(value<32||value==127)return false;continue;}
        if(value>=0xc2&&value<=0xdf){count=1;value&=31;minimum=0x80;}
        else if(value>=0xe0&&value<=0xef){count=2;value&=15;minimum=0x800;}
        else if(value>=0xf0&&value<=0xf4){count=3;value&=7;minimum=0x10000;}
        else return false;
        if((size_t)(end-p)<count)return false;
        for(unsigned i=0;i<count;i++){if((*p&0xc0)!=0x80)return false;value=(value<<6)|(*p++&63);}
        if(value<minimum||value>0x10ffff||(value>=0xd800&&value<=0xdfff)||(value>=0x80&&value<0xa0))return false;
    }
    return true;
}
skac_result_t skac_config_validate(const skac_config_t *c)
{
    if (!c) return SKAC_INVALID;
    if (!skac_target_supported(c->target)) return SKAC_UNSUPPORTED;
    if (!valid_pin(c->led_gpio) || !valid_pin(c->button_gpio) ||
        c->output_count > SKAC_MAX_OUTPUTS) return SKAC_INVALID;
    uint64_t used = 0;
    const int system_pins[] = {c->led_gpio, c->button_gpio};
    for (size_t i = 0; i < 2; ++i) {
        if (system_pins[i] < 0) continue;
        const uint64_t mask = UINT64_C(1) << (unsigned)system_pins[i];
        if (used & mask) return SKAC_CONFLICT;
        used |= mask;
    }
    for (size_t i = 0; i < c->output_count; ++i) {
        const skac_output_t *o = &c->outputs[i];
        if (o->gpio < 0 || !valid_pin(o->gpio)) return SKAC_INVALID;
        const uint64_t mask = UINT64_C(1) << (unsigned)o->gpio;
        if (used & mask) return SKAC_CONFLICT;
        used |= mask;
        if(!skac_label_valid(o->name,sizeof(o->name)))return SKAC_INVALID;
        for (size_t j = 0; j < i; ++j)
            if (strcmp(o->name, c->outputs[j].name) == 0) return SKAC_CONFLICT;
    }
    return SKAC_OK;
}
skac_result_t skac_config_encode(const skac_config_t *c, uint8_t *out,
                                  size_t capacity, size_t *written)
{
    if (written) *written = 0;
    if (!out || !written) return SKAC_INVALID;
    skac_result_t r = skac_config_validate(c);
    if (r != SKAC_OK) return r;
    const size_t length = 32u + (size_t)c->output_count * 40u;
    if (capacity < length) return SKAC_CAPACITY;
    memset(out, 0, length);
    memcpy(out, "SKCF", 4);
    out[4] = SKAC_CONFIG_SCHEMA;
    out[6] = (uint8_t)c->target;
    put64(out + 8, c->generation);
    out[16] = (uint8_t)length;
    out[17] = (uint8_t)(length >> 8);
    out[20] = (uint8_t)c->led_gpio;
    out[21] = c->led_active_low;
    out[22] = (uint8_t)c->button_gpio;
    out[23] = c->button_active_low;
    out[24] = c->output_count;
    for (size_t i = 0; i < c->output_count; ++i) {
        uint8_t *p = out + 28 + i * 40;
        const skac_output_t *o = &c->outputs[i];
        p[0] = (uint8_t)o->gpio;
        p[1] = o->active_low;
        p[2] = 0;
        p[3] = o->disabled ? 1u : 0u;
        memcpy(p + 8, o->name, strlen(o->name));
    }
    put32(out + length - 4, skac_crc32(out, length - 4));
    *written = length;
    return SKAC_OK;
}
skac_result_t skac_config_decode(const uint8_t *p, size_t length,
                                  skac_target_t target, skac_config_t *out)
{
    if (!p || !out) return SKAC_INVALID;
    if (length < 32 || length > SKAC_CONFIG_WIRE_MAX) return SKAC_CORRUPT;
    if (memcmp(p, "SKCF", 4) || get32(p + length - 4) != skac_crc32(p, length - 4))
        return SKAC_CORRUPT;
    const uint8_t schema = p[4];
    if ((schema != 1u && schema != SKAC_CONFIG_SCHEMA) || p[5] ||
        p[6] != (uint8_t)target || !skac_target_supported(target))
        return SKAC_UNSUPPORTED;
    if (p[7] || p[18] || p[19] || p[25] || p[26] || p[27] ||
        ((size_t)p[16] | ((size_t)p[17] << 8)) != length ||
        p[24] > SKAC_MAX_OUTPUTS || length != 32u + (size_t)p[24] * 40u)
        return SKAC_CORRUPT;
    if (p[21] > 1 || p[23] > 1) return SKAC_CORRUPT;
    skac_config_t c;
    skac_config_defaults(target, &c);
    c.generation = get64(p + 8);
    c.led_gpio = p[20] == 255 ? -1 : (p[20] < 64 ? (int8_t)p[20] : -2);
    c.led_active_low = p[21] != 0;
    c.button_gpio = p[22] == 255 ? -1 : (p[22] < 64 ? (int8_t)p[22] : -2);
    c.button_active_low = p[23] != 0;
    c.output_count = p[24];
    for (size_t i = 0; i < c.output_count; ++i) {
        const uint8_t *entry = p + 28 + i * 40;
        if (entry[0] >= 64 || entry[1] > 1 || entry[3] > 1) return SKAC_CORRUPT;
        if (schema == 1u) {
            const uint32_t old_pulse_ms = get32(entry + 4);
            if ((entry[2] == 1u && (!old_pulse_ms || old_pulse_ms > SKAC_PULSE_MAX_MS)) ||
                (entry[2] == 2u && old_pulse_ms) ||
                (entry[2] != 1u && entry[2] != 2u)) return SKAC_CORRUPT;
        } else if (entry[2] || entry[4] || entry[5] || entry[6] || entry[7]) {
            return SKAC_CORRUPT;
        }
        skac_output_t *o = &c.outputs[i];
        o->gpio = (int8_t)entry[0];
        o->active_low = entry[1] != 0;
        o->disabled = entry[3] != 0;
        memcpy(o->name, entry + 8, sizeof(o->name));
        const char *end = memchr(o->name, 0, sizeof(o->name));
        if (!end) return SKAC_CORRUPT;
        for (const char *q = end; q < o->name + sizeof(o->name); ++q)
            if (*q) return SKAC_CORRUPT;
    }
    skac_result_t r = skac_config_validate(&c);
    if (r != SKAC_OK) return r;
    *out = c;
    return SKAC_OK;
}
