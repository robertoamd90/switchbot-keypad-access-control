// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "access_persist.h"

// Transient compact profile images. Each allocation is bounded independently of
// configured capacity, and an empty/small profile consumes only its encoded size.
#define ACCESS_SNAPSHOT_BLOCK_SIZE 512u
typedef struct access_snapshot_block access_snapshot_block_t;
typedef struct {
    access_snapshot_block_t *first, *last;
    size_t size;
    access_http_data_t *pins[SKAC_MAX_ACTIONS];
} access_snapshot_t;
void access_snapshot_free(access_snapshot_t *);
bool access_snapshot_capture(access_snapshot_t *, const access_settings_t *);
bool access_snapshot_replay(const access_snapshot_t *, access_persist_write_fn,
                            void *context, size_t *written);
// Replaces initialized settings using the snapshot's pinned request bytes.
bool access_snapshot_restore(const access_snapshot_t *, skac_target_t, access_settings_t *);
bool access_snapshot_matches(const access_snapshot_t *, access_persist_read_fn, void *context);
