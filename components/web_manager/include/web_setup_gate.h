// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef uint32_t (*web_setup_active_count_fn)(void *context);
typedef void (*web_setup_delay_fn)(uint32_t milliseconds, void *context);
typedef bool (*web_setup_quiesce_fn)(void *context);
typedef esp_err_t (*web_setup_start_fn)(void *context);

bool web_setup_wait_for_idle(web_setup_active_count_fn active_count,
                             web_setup_delay_fn delay,
                             void *context,
                             uint32_t timeout_ms,
                             uint32_t poll_ms);
esp_err_t web_setup_run_after_quiesce(web_setup_quiesce_fn quiesce,
                                      web_setup_start_fn start,
                                      void *context);
esp_err_t web_setup_stream_admit(bool setup_busy,
                                 web_setup_start_fn begin_stream,
                                 void *context);
