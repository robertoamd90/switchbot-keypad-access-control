// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "access_json.h"
#include "access_manager.h"
// Native read-only view: one stable profile snapshot, bounded streamed rows.
// Callback performs I/O only after the local execution mutex has been released.
bool access_view_write(access_json_callback_t, void *, bool config_only);
cJSON *access_output_array_json(const access_output_snapshot_t *, uint64_t now_ms);
cJSON *access_output_snapshot_json(const access_output_snapshot_t *, uint64_t now_ms);
