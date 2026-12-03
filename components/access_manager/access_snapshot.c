// SPDX-License-Identifier: GPL-3.0-only
#include "access_snapshot.h"
#include <stdlib.h>
#include <string.h>

struct access_snapshot_block {
    struct access_snapshot_block *next;
    size_t used;
    const uint8_t *borrowed;
    uint8_t bytes[];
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
    for (size_t i = 0; i < SKAC_MAX_ACTIONS; i++)
        access_http_data_release(snapshot->pins[i]);
    memset(snapshot, 0, sizeof(*snapshot));
}

static void append_block(access_snapshot_t *snapshot, access_snapshot_block_t *block)
{
    block->next = NULL;
    if (snapshot->last)
        snapshot->last->next = block;
    else
        snapshot->first = block;
    snapshot->last = block;
}

static const uint8_t *block_data(const access_snapshot_block_t *block)
{
    return block->borrowed ? block->borrowed : block->bytes;
}

typedef struct {
    access_snapshot_t *snapshot;
    size_t used;
    uint8_t bytes[ACCESS_SNAPSHOT_BLOCK_SIZE];
} snapshot_writer_t;

static bool snapshot_flush(snapshot_writer_t *writer)
{
    if (!writer->used)
        return true;
    access_snapshot_block_t *block = malloc(sizeof(*block) + writer->used);
    if (!block)
        return false;
    block->used = writer->used;
    block->borrowed = NULL;
    memcpy(block->bytes, writer->bytes, writer->used);
    append_block(writer->snapshot, block);
    writer->used = 0;
    return true;
}

static bool snapshot_write(void *context, const uint8_t *data, size_t size)
{
    snapshot_writer_t *writer = context;
    while (size) {
        size_t take = sizeof(writer->bytes) - writer->used;
        if (take > size)
            take = size;
        memcpy(writer->bytes + writer->used, data, take);
        writer->used += take;
        writer->snapshot->size += take;
        if (writer->used == sizeof(writer->bytes) && !snapshot_flush(writer))
            return false;
        data += take;
        size -= take;
    }
    return true;
}

static bool snapshot_borrow(void *context, const uint8_t *data, size_t size)
{
    if (!size)
        return true;
    snapshot_writer_t *writer = context;
    if (!snapshot_flush(writer))
        return false;
    access_snapshot_block_t *block = malloc(sizeof(*block));
    if (!block)
        return false;
    block->borrowed = data;
    block->used = size;
    append_block(writer->snapshot, block);
    writer->snapshot->size += size;
    return true;
}

bool access_snapshot_capture(access_snapshot_t *snapshot, const access_settings_t *settings)
{
    if (!snapshot || snapshot->first || snapshot->last || snapshot->size ||
        !settings || settings->core.policy.action_count > SKAC_MAX_ACTIONS)
        return false;
    for (size_t i = 0; i < settings->core.policy.action_count; i++) {
        const access_action_info_t *info = &settings->actions[i];
        if (settings->core.policy.actions[i].kind == SKAC_ACTION_HTTP && info->http.is_external) {
            snapshot->pins[i] = info->http.external;
            access_http_data_retain(snapshot->pins[i]);
        }
    }
    size_t written = 0;
    snapshot_writer_t writer = {.snapshot = snapshot};
    if (!access_persist_encode_borrowed(settings, snapshot_write, snapshot_borrow, &writer, &written) ||
        !snapshot_flush(&writer) || written != snapshot->size) {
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
        if (!write(context, block_data(block), block->used))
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
        memcpy(out, block_data(reader->block) + reader->offset, take);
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
    access_settings_release(settings);
    return access_persist_decode_pinned(snapshot->size, target, snapshot_read, &reader,
                                        settings, snapshot->pins);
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
            if (!read(context, bytes, take) || memcmp(bytes, block_data(block) + offset, take))
                return false;
            offset += take;
        }
    return true;
}
