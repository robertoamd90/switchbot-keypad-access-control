// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "access_json.h"
// Native read-only view: one stable profile snapshot, bounded streamed rows.
// Callback performs I/O only after the local execution mutex has been released.
bool access_view_write(access_json_callback_t, void *, bool config_only);
