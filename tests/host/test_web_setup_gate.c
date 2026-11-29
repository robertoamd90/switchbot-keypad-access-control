// SPDX-License-Identifier: GPL-3.0-only
#include "web_setup_gate.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint32_t active_streams;
    uint32_t drain_after_polls;
    uint32_t polls;
    uint32_t elapsed_ms;
    uint32_t started;
} fake_server_t;

static uint32_t active_count(void *context)
{
    return ((fake_server_t *)context)->active_streams;
}

static void fake_delay(uint32_t milliseconds, void *context)
{
    fake_server_t *server=context;
    server->elapsed_ms+=milliseconds;
    ++server->polls;
    if (server->drain_after_polls && server->polls>=server->drain_after_polls)
        server->active_streams=0;
}

static bool fake_quiesce(void *context)
{
    return web_setup_wait_for_idle(active_count,fake_delay,context,6000,50);
}

static esp_err_t fake_start(void *context)
{
    fake_server_t *server=context;
    assert(server->active_streams==0);
    ++server->started;
    return ESP_OK;
}

int main(void)
{
    fake_server_t stuck={.active_streams=1};
    assert(!web_setup_wait_for_idle(active_count,fake_delay,&stuck,6000,50));
    assert(stuck.elapsed_ms==6000 && stuck.active_streams==1);
    assert(web_setup_run_after_quiesce(fake_quiesce,fake_start,&stuck)==ESP_ERR_TIMEOUT);
    assert(stuck.started==0 && stuck.elapsed_ms==12000);

    fake_server_t draining={.active_streams=1,.drain_after_polls=3};
    assert(web_setup_run_after_quiesce(fake_quiesce,fake_start,&draining)==ESP_OK);
    assert(draining.elapsed_ms==150 && draining.polls==3 && draining.active_streams==0);
    assert(draining.started==1);
    fake_server_t viewer={0};
    assert(web_setup_stream_admit(true,fake_start,&viewer)==ESP_ERR_INVALID_STATE);
    assert(viewer.started==0);
    assert(web_setup_stream_admit(false,fake_start,&viewer)==ESP_OK);
    assert(viewer.started==1);
    puts("PASS setup admission waits for SSE cleanup and rejects a timed-out drain");
    return 0;
}
