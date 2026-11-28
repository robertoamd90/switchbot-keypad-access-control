// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>

typedef struct {
    void *context;
    bool (*try_lock)(void *context);
    bool (*ready)(void *context);
    int (*send)(void *context, const char *topic, const char *payload);
    void (*unlock)(void *context);
} mqtt_publish_gate_ops_t;

typedef bool (*mqtt_publish_guard_fn)(void *context);

// The production publisher and its host tests share this admission sequence.
// The guard runs under the publisher mutex, immediately before send. Send
// acceptance is only submission; it does not prove broker or consumer receipt.
static inline int mqtt_publish_gate_submit(const mqtt_publish_gate_ops_t *ops,
                                           const char *topic, const char *payload,
                                           mqtt_publish_guard_fn guard, void *guard_context)
{
    if (!ops || !ops->try_lock || !ops->ready || !ops->send || !ops->unlock || !guard ||
        !topic || !payload || !ops->try_lock(ops->context))
        return -1;
    int result = -1;
    if (ops->ready(ops->context) && guard(guard_context))
        result = ops->send(ops->context, topic, payload);
    ops->unlock(ops->context);
    return result < 0 ? -1 : 0;
}
