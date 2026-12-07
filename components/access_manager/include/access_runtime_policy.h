// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define ACCESS_EVENT_MAX_AGE_MS UINT64_C(2000)

// Monotonic-clock regression and old queue entries both fail closed.
static inline bool access_event_is_fresh(uint64_t received_ms, uint64_t now_ms)
{
    return now_ms >= received_ms && now_ms - received_ms <= ACCESS_EVENT_MAX_AGE_MS;
}

// HTTP actions (ADR-041 D3). The worker is sequential and HTTPS requests share
// one TLS gate with cloud setup calls, so a request can legitimately wait behind
// another one (a TLS request takes 1-3 s on the bench). The 2 s MQTT rule would
// drop the second HTTPS action of an event almost always. A request must START
// within 10 s of its event - the maximum per-request timeout - and is otherwise
// dropped, never sent late. The deadline is rechecked after the gate is acquired.
#define ACCESS_HTTP_START_MAX_AGE_MS UINT64_C(10000)

static inline bool access_http_request_is_valid(uint64_t received_ms, uint64_t now_ms,
                                                uint32_t request_revision,
                                                uint32_t current_revision, bool online)
{
    return online && request_revision == current_revision && now_ms >= received_ms &&
           now_ms - received_ms <= ACCESS_HTTP_START_MAX_AGE_MS;
}

static inline bool access_mqtt_publication_is_valid(uint64_t received_ms, uint64_t now_ms,
                                                    uint32_t publication_revision,
                                                    uint32_t current_revision, bool online)
{
    return online && publication_revision == current_revision &&
           access_event_is_fresh(received_ms, now_ms);
}

typedef struct {
    void *context;
    bool (*try_edit_lock)(void *context);
    int (*publish)(void *context);
    void (*release_edit_lock)(void *context);
} access_mqtt_edit_gate_ops_t;

// Serialize the last MQTT publication admission with configuration activation.
// The lock is acquired without waiting and is held only for the publisher call.
static inline int access_mqtt_edit_gate_submit(const access_mqtt_edit_gate_ops_t *ops)
{
    if (!ops || !ops->try_edit_lock || !ops->publish || !ops->release_edit_lock ||
        !ops->try_edit_lock(ops->context))
        return -1;
    const int result = ops->publish(ops->context);
    ops->release_edit_lock(ops->context);
    return result < 0 ? -1 : 0;
}
