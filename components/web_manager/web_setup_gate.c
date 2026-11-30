// SPDX-License-Identifier: GPL-3.0-only
#include "web_setup_gate.h"

bool web_setup_wait_for_idle(web_setup_active_count_fn active_count,
                             web_setup_delay_fn delay,
                             void *context,
                             uint32_t timeout_ms,
                             uint32_t poll_ms)
{
    if (!active_count || !delay || !poll_ms) return false;
    uint32_t waited = 0;
    while (active_count(context) && waited < timeout_ms) {
        const uint32_t remaining = timeout_ms - waited;
        const uint32_t pause = poll_ms < remaining ? poll_ms : remaining;
        delay(pause, context);
        waited += pause;
    }
    return active_count(context) == 0;
}

esp_err_t web_setup_run_after_quiesce(web_setup_quiesce_fn quiesce,
                                      web_setup_start_fn start,
                                      void *context)
{
    if (!quiesce || !start) return ESP_ERR_INVALID_ARG;
    if (!quiesce(context)) return ESP_ERR_TIMEOUT;
    return start(context);
}

esp_err_t web_setup_stream_admit(bool setup_busy,
                                 web_setup_start_fn begin_stream,
                                 void *context)
{
    if (!begin_stream) return ESP_ERR_INVALID_ARG;
    if (setup_busy) return ESP_ERR_INVALID_STATE;
    return begin_stream(context);
}
