// SPDX-License-Identifier: GPL-3.0-only
#include "access_snapshot.h"
#include <stdlib.h>
#include <string.h>

struct access_snapshot_block {
    struct access_snapshot_block *next;
    size_t used;
    uint8_t bytes[ACCESS_SNAPSHOT_BLOCK_SIZE];
};
typedef struct {
    const access_snapshot_block_t *block;
    size_t offset;
} access_snapshot_reader_t;

void access_snapshot_free(access_snapshot_t *snapshot)
{
    if (!snapshot)
        return;
    access_snapshot_block_t *block = snapshot->first;
    while (block) {
        access_snapshot_block_t *next = block->next;
        free(block);
        block = next;
    }
    memset(snapshot, 0, sizeof(*snapshot));
}

static bool snapshot_write(void *context, const uint8_t *data, size_t size)
{
    access_snapshot_t *snapshot = context;
    if (size > ACCESS_PERSIST_MAX - snapshot->size)
        return false;
    while (size) {
        if (!snapshot->last || snapshot->last->used == ACCESS_SNAPSHOT_BLOCK_SIZE) {
            access_snapshot_block_t *block = malloc(sizeof(*block));
            if (!block)
                return false;
            block->next = NULL;
            block->used = 0;
            if (snapshot->last)
                snapshot->last->next = block;
            else
                snapshot->first = block;
            snapshot->last = block;
        }
        size_t take = ACCESS_SNAPSHOT_BLOCK_SIZE - snapshot->last->used;
        if (take > size)
            take = size;
        memcpy(snapshot->last->bytes + snapshot->last->used, data, take);
        snapshot->last->used += take;
        snapshot->size += take;
        data += take;
        size -= take;
    }
    return true;
}

bool access_snapshot_capture(access_snapshot_t *snapshot, const access_settings_t *settings)
{
    if (!snapshot || snapshot->first || snapshot->last || snapshot->size)
        return false;
    size_t written = 0;
    if (!access_persist_encode_stream(settings, snapshot_write, snapshot, &written) ||
        written != snapshot->size) {
        access_snapshot_free(snapshot);
        return false;
    }
    return true;
}

bool access_snapshot_replay(const access_snapshot_t *snapshot, access_persist_write_fn write,
                            void *context, size_t *written)
{
    if (written)
        *written = 0;
    if (!snapshot || !snapshot->size || !write || !written)
        return false;
    for (const access_snapshot_block_t *block = snapshot->first; block; block = block->next) {
        if (!write(context, block->bytes, block->used))
            return false;
        *written += block->used;
    }
    return *written == snapshot->size;
}

static bool snapshot_read(void *context, uint8_t *out, size_t size)
{
    access_snapshot_reader_t *reader = context;
    while (size) {
        if (!reader->block)
            return false;
        size_t take = reader->block->used - reader->offset;
        if (take > size)
            take = size;
        memcpy(out, reader->block->bytes + reader->offset, take);
        reader->offset += take;
        out += take;
        size -= take;
        if (reader->offset == reader->block->used) {
            reader->block = reader->block->next;
            reader->offset = 0;
        }
    }
    return true;
}

bool access_snapshot_restore(const access_snapshot_t *snapshot, skac_target_t target,
                             access_settings_t *settings)
{
    if (!snapshot)
        return false;
    access_snapshot_reader_t reader = {.block = snapshot->first};
    // No allocation: a captured, private image can restore the live preimage
    // even when allocation of the proposed postimage has just failed.
    return access_persist_decode_stream(snapshot->size, target, snapshot_read, &reader, settings);
}

bool access_snapshot_matches(const access_snapshot_t *snapshot, access_persist_read_fn read,
                             void *context)
{
    if (!snapshot || !snapshot->size || !read)
        return false;
    uint8_t bytes[128];
    for (const access_snapshot_block_t *block = snapshot->first; block; block = block->next)
        for (size_t offset = 0; offset < block->used;) {
            size_t take = block->used - offset;
            if (take > sizeof(bytes))
                take = sizeof(bytes);
            if (!read(context, bytes, take) || memcmp(bytes, block->bytes + offset, take))
                return false;
            offset += take;
        }
    return true;
}
