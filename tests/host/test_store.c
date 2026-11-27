// SPDX-License-Identifier: GPL-3.0-only
#include "skac_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t data[3][SKAC_CONFIG_WIRE_MAX];
    size_t lengths[3];
    unsigned writes, fail_write;
    bool fail_after_write, corrupt_stage;
} fake_t;
static size_t index_of(const char *key)
{
    if (!strcmp(key, "bank0")) return 0;
    if (!strcmp(key, "bank1")) return 1;
    assert(!strcmp(key, "active"));
    return 2;
}
static skac_result_t read_key(void *ctx, const char *key, uint8_t *p, size_t cap, size_t *n)
{
    fake_t *f = ctx;
    size_t i = index_of(key);
    if (!f->lengths[i]) return SKAC_NOT_FOUND;
    if (f->lengths[i] > cap) return SKAC_CORRUPT;
    *n = f->lengths[i];
    memcpy(p, f->data[i], *n);
    return SKAC_OK;
}
static skac_result_t write_key(void *ctx, const char *key, const uint8_t *p, size_t n)
{
    fake_t *f = ctx;
    const bool fail = ++f->writes == f->fail_write;
    if (fail && !f->fail_after_write) return SKAC_STORAGE_ERROR;
    size_t i = index_of(key);
    assert(n <= sizeof(f->data[i]));
    memcpy(f->data[i], p, n);
    f->lengths[i] = n;
    if (f->corrupt_stage && i != 2) f->data[i][0] ^= 1;
    return fail ? SKAC_STORAGE_ERROR : SKAC_OK;
}
int main(void)
{
    fake_t f = {0};
    skac_store_io_t io = {.context=&f, .read=read_key, .write=write_key};
    skac_config_t c, out;
    skac_config_defaults(SKAC_TARGET_ESP32, &c);
    assert(skac_store_load(&io, c.target, &out) == SKAC_NOT_FOUND);
    assert(skac_store_save(&io, &c, 1) == SKAC_CONFLICT && f.writes == 0);
    assert(skac_store_save(&io, &c, 0) == SKAC_OK);
    assert(skac_store_load(&io, c.target, &out) == SKAC_OK && out.generation == 1);
    assert(c.generation == 0); // caller's candidate was not mutated
    fake_t baseline = f;
    c.led_gpio = 4; // structural config only, no GPIO operation in this suite
    for (unsigned boundary = 1; boundary <= 2; ++boundary) {
        f = baseline; f.fail_write = f.writes + boundary;
        assert(skac_store_save(&io, &c, 1) == SKAC_STORAGE_ERROR);
        assert(skac_store_load(&io, c.target, &out) == SKAC_OK);
        assert(out.generation == 1 && out.led_gpio == -1);
    }
    // Commit may have succeeded even if the backend reports failure: reload.
    f = baseline; f.fail_write = f.writes + 2; f.fail_after_write = true;
    assert(skac_store_save(&io, &c, 1) == SKAC_STORAGE_ERROR);
    assert(skac_store_load(&io, c.target, &out) == SKAC_OK && out.generation == 2);
    assert(out.led_gpio == 4);
    f = baseline; f.corrupt_stage = true;
    assert(skac_store_save(&io, &c, 1) == SKAC_CORRUPT);
    assert(skac_store_load(&io, c.target, &out) == SKAC_OK && out.generation == 1);
    f = baseline;
    assert(skac_store_save(&io, &c, 0) == SKAC_CONFLICT);
    assert(skac_store_save(&io, &c, UINT64_MAX) == SKAC_CAPACITY);
    assert(skac_store_save(&io, &c, 1) == SKAC_OK);
    assert(skac_store_load(&io, c.target, &out) == SKAC_OK && out.generation == 2);
    assert(skac_store_save(&io, &c, 1) == SKAC_CONFLICT); // stale editor
    assert(skac_store_load(&io, SKAC_TARGET_ESP32C3, &out) == SKAC_UNSUPPORTED);
    // Damage to authoritative config must not revive the older bank/revocations.
    f.data[1][0] ^= 1;
    skac_config_t before = out;
    assert(skac_store_load(&io, c.target, &out) == SKAC_CORRUPT);
    assert(memcmp(&out, &before, sizeof(out)) == 0);
    assert(skac_store_save(&io, &c, 2) == SKAC_CORRUPT);
    f = baseline; f.data[2][0] ^= 1;
    assert(skac_store_load(&io, c.target, &out) == SKAC_CORRUPT);
    f = baseline; f.lengths[0] = 0;
    assert(skac_store_load(&io, c.target, &out) == SKAC_CORRUPT);
    puts("PASS store: unconfigured, CAS, write cuts, ambiguous commit, readback, corruption fails closed");
    return 0;
}
