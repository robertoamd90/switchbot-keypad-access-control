// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "access_json.h"
#include "access_manager.h"
// Native read-only view: one stable profile snapshot, bounded streamed rows.
// Callback performs I/O only after the local execution mutex has been released.
bool access_view_write(access_json_callback_t, void *, bool config_only);
// Event-driven data only ({"observations":[...],"status":{...}}): no configuration
// capture, so a keypad event does not re-serialize the profile (resource plan S1a).
bool access_view_live_write(access_json_callback_t, void *);
// Compact .skac backup with the same lock-scoped capture; nothing is written on failure.
bool access_view_backup_write(access_persist_write_fn, void *, size_t *written);
// Revision checked private HTTP editor view. The returned object owns copies;
// Bearer Authorization values are removed before leaving this API.
skac_result_t access_view_action_details(uint32_t id, uint32_t revision, cJSON **details,
                                         const char **error);
cJSON *access_output_array_json(const access_output_snapshot_t *, uint64_t now_ms);
bool access_output_array_write(const access_output_snapshot_t *, uint64_t now_ms, access_json_callback_t, void *);
cJSON *access_output_snapshot_json(const access_output_snapshot_t *, uint64_t now_ms);
