// SPDX-License-Identifier: GPL-3.0-only
#include "skac_owner_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
// Deliberately synthetic records/provider; does not claim native encryption,
// real passwords, power-loss behavior or an authorized ownership workflow.
typedef struct {
    bool protected, exists, fail_read, fail_before, fail_after, mismatch;
    unsigned reads, writes, checks, fail_check;
    size_t length;
    uint8_t bytes[SKAC_OWNER_WIRE_SIZE];
} fake_t;
static skac_result_t protection(void *context)
{
    fake_t *f = context;
    ++f->checks;
    return f->protected && f->checks != f->fail_check ? SKAC_OK : SKAC_UNSUPPORTED;
}
static skac_result_t read_blob(void *context, uint8_t *out, size_t capacity, size_t *n)
{
    fake_t *f = context;
    ++f->reads;
    if (f->fail_read) return SKAC_STORAGE_ERROR;
    if (!f->exists) return SKAC_NOT_FOUND;
    if (f->length > capacity) return SKAC_CORRUPT;
    memcpy(out, f->bytes, f->length);
    *n = f->length;
    if (f->mismatch) out[0] ^= 1u;
    return SKAC_OK;
}
static skac_result_t write_blob(void *context, const uint8_t *bytes, size_t n)
{
    fake_t *f = context;
    ++f->writes;
    if (f->fail_before) return SKAC_STORAGE_ERROR;
    assert(n == sizeof(f->bytes));
    memcpy(f->bytes, bytes, n);
    f->length = n;
    f->exists = true;
    return f->fail_after ? SKAC_STORAGE_ERROR : SKAC_OK;
}
static skac_owner_io_t backend(fake_t *f)
{
    return (skac_owner_io_t){.context=f, .protection=protection,
        .read=read_blob, .write=write_blob};
}
static skac_auth_record_t record(void)
{
    skac_auth_record_t r = {.version=SKAC_AUTH_RECORD_VERSION, .iterations=SKAC_AUTH_ITERATIONS};
    memset(r.salt, 0x19, sizeof(r.salt));
    memset(r.verifier, 0x27, sizeof(r.verifier));
    return r;
}
static void crc(fake_t *f)
{
    const uint32_t c = skac_crc32(f->bytes, 88);
    for (size_t i = 0; i < 4; ++i) f->bytes[88+i] = (uint8_t)(c >> (8u*i));
}
static void unchanged(const skac_owner_io_t *io, skac_result_t expected)
{
    skac_owner_snapshot_t out, before;
    memset(&out, 0xa5, sizeof(out));
    before = out;
    assert(skac_owner_load(io, &out) == expected);
    assert(!memcmp(&out, &before, sizeof(out)));
}
int main(void)
{
    fake_t f = {0};
    skac_owner_io_t io = backend(&f);
    skac_auth_record_t r = record();
    unchanged(&io, SKAC_UNSUPPORTED);
    assert(skac_owner_save(&io, &r, 0) == SKAC_UNSUPPORTED);
    assert(!f.reads && !f.writes);
    f.protected = true;
    unchanged(&io, SKAC_NOT_FOUND);
    assert(skac_owner_save(&io, &r, 1) == SKAC_CONFLICT);
    assert(skac_owner_save(&io, &r, 0) == SKAC_OK);
    skac_owner_snapshot_t out;
    assert(skac_owner_load(&io, &out) == SKAC_OK && out.generation == 1);
    assert(!memcmp(&out.record, &r, sizeof(r)));
    assert(f.length == SKAC_OWNER_WIRE_SIZE && f.bytes[8] == 1);
    assert(skac_owner_save(&io, &r, 0) == SKAC_CONFLICT);
    const fake_t saved = f;
    // Every truncated length and every changed byte must fail without output.
    for (size_t i = 0; i < sizeof(f.bytes); ++i) {
        f = saved; f.length = i;
        unchanged(&io, SKAC_CORRUPT);
        f = saved; f.bytes[i] ^= 1u;
        unchanged(&io, SKAC_CORRUPT);
    }
    // Valid CRC does not bypass schema/canonical/generation/KDF/nonzero checks.
    const size_t invalid_offsets[] = {4,5,6,7,8,16,20};
    for (size_t i = 0; i < sizeof(invalid_offsets)/sizeof(invalid_offsets[0]); ++i) {
        f = saved;
        const size_t offset = invalid_offsets[i];
        f.bytes[offset] = offset >= 8 ? 0 : 2;
        crc(&f);
        unchanged(&io, SKAC_CORRUPT);
        assert(skac_owner_save(&io, &r, 1) == SKAC_CORRUPT);
        assert(f.writes == saved.writes);
    }
    f = saved; memset(f.bytes+24, 0, 32); crc(&f); unchanged(&io, SKAC_CORRUPT);
    f = saved; memset(f.bytes+56, 0, 32); crc(&f); unchanged(&io, SKAC_CORRUPT);
    f = saved; f.fail_read = true;
    unchanged(&io, SKAC_STORAGE_ERROR);
    assert(skac_owner_save(&io, &r, 1) == SKAC_STORAGE_ERROR);
    assert(f.writes == saved.writes);
    // Failure before replacement preserves old; error after commit requires reload.
    f = saved; f.fail_before = true;
    assert(skac_owner_save(&io, &r, 1) == SKAC_STORAGE_ERROR);
    assert(skac_owner_load(&io, &out) == SKAC_OK && out.generation == 1);
    f = saved; f.fail_after = true;
    assert(skac_owner_save(&io, &r, 1) == SKAC_STORAGE_ERROR);
    f.fail_after = false;
    assert(skac_owner_load(&io, &out) == SKAC_OK && out.generation == 2);
    assert(skac_owner_save(&io, &r, 1) == SKAC_CONFLICT);
    // Lost protection between stages blocks the operation without fallback.
    f = saved; f.fail_check = f.checks+2;
    assert(skac_owner_save(&io, &r, 1) == SKAC_UNSUPPORTED && f.writes == saved.writes);
    f = saved; f.fail_check = f.checks+3;
    assert(skac_owner_save(&io, &r, 1) == SKAC_UNSUPPORTED && f.writes == saved.writes+1);
    // Readback corruption is reported even after the new blob became durable.
    f = saved; f.exists = false; f.mismatch = true;
    assert(skac_owner_save(&io, &r, 0) == SKAC_CORRUPT);
    f.mismatch = false;
    assert(skac_owner_load(&io, &out) == SKAC_OK && out.generation == 1);
    // No wrapping generations, weak records, null callbacks or partial writes.
    f = saved;
    assert(skac_owner_save(&io, &r, UINT64_MAX) == SKAC_INVALID);
    r.iterations = SKAC_AUTH_ITERATIONS-1;
    assert(!skac_auth_record_valid(&r));
    assert(skac_owner_save(&io, &r, 1) == SKAC_INVALID);
    assert(f.writes == saved.writes);
    assert(skac_owner_load(NULL, &out) == SKAC_INVALID);
    io.protection = NULL;
    assert(skac_owner_load(&io, &out) == SKAC_INVALID);
    assert(!skac_crypto_equal(NULL, f.bytes, 1));
    assert(!skac_crypto_equal(f.bytes, f.bytes, 0));
    assert(!skac_crypto_equal(f.bytes, f.bytes, SKAC_CRYPTO_SPAN_MAX+1));
    puts("owner protected-store tests passed (synthetic backend only)");
}
