// SPDX-License-Identifier: GPL-3.0-only
// The same admission gate is used immediately before the production SDK call.
#include "mqtt_publish_gate.h"
#include "access_runtime_policy.h"
#include <assert.h>
#include <string.h>

typedef struct {
    bool lock_available, ready, online;
    bool expire_on_lock, revise_on_lock;
    uint64_t received_ms, now_ms;
    uint32_t publication_revision, current_revision;
    unsigned sends, unlocks;
} mock_t;

static bool try_lock(void *context)
{
    mock_t *mock = context;
    if (!mock->lock_available)
        return false;
    if (mock->expire_on_lock)
        mock->now_ms = mock->received_ms + ACCESS_EVENT_MAX_AGE_MS + 1u;
    if (mock->revise_on_lock)
        ++mock->current_revision;
    return true;
}

static bool ready(void *context) { return ((mock_t *)context)->ready; }

static int send_message(void *context, const char *topic, const char *payload)
{
    mock_t *mock = context;
    assert(!strcmp(topic, "test/topic"));
    assert(!strcmp(payload, "test"));
    ++mock->sends;
    return 42; // Client accepted submission; no broker acknowledgement is modeled.
}

static void unlock(void *context) { ++((mock_t *)context)->unlocks; }

static bool still_valid(void *context)
{
    const mock_t *mock = context;
    return access_mqtt_publication_is_valid(
        mock->received_ms, mock->now_ms, mock->publication_revision,
        mock->current_revision, mock->online);
}

static int submit(mock_t *mock)
{
    const mqtt_publish_gate_ops_t ops = {
        .context = mock,
        .try_lock = try_lock,
        .ready = ready,
        .send = send_message,
        .unlock = unlock,
    };
    return mqtt_publish_gate_submit(&ops, "test/topic", "test", still_valid, mock);
}

typedef struct {
    bool edit_busy, edit_lease_held, publish_succeeded;
    unsigned publishes, unlocks;
    bool edit_could_start_during_publish;
} edit_gate_mock_t;

static bool try_edit_lock(void *context)
{
    edit_gate_mock_t *mock = context;
    if (mock->edit_busy)
        return false;
    mock->edit_lease_held = true;
    return true;
}

static int publish_with_edit_lease(void *context)
{
    edit_gate_mock_t *mock = context;
    assert(mock->edit_lease_held);
    mock->edit_could_start_during_publish = !mock->edit_lease_held;
    ++mock->publishes;
    return mock->publish_succeeded ? 0 : -1;
}

static void release_edit_lock(void *context)
{
    edit_gate_mock_t *mock = context;
    assert(mock->edit_lease_held);
    mock->edit_lease_held = false;
    ++mock->unlocks;
}

static int submit_with_edit_lease(edit_gate_mock_t *mock)
{
    const access_mqtt_edit_gate_ops_t ops = {
        .context = mock,
        .try_edit_lock = try_edit_lock,
        .publish = publish_with_edit_lease,
        .release_edit_lock = release_edit_lock,
    };
    return access_mqtt_edit_gate_submit(&ops);
}

static mock_t valid_mock(void)
{
    return (mock_t){
        .lock_available = true,
        .ready = true,
        .online = true,
        .received_ms = 1000,
        .now_ms = 3000,
        .publication_revision = 7,
        .current_revision = 7,
    };
}

int main(void)
{
    mock_t mock = valid_mock();
    assert(submit(&mock) == 0 && mock.sends == 1 && mock.unlocks == 1);

    mock = valid_mock();
    mock.lock_available = false;
    assert(submit(&mock) < 0 && mock.sends == 0 && mock.unlocks == 0);

    mock = valid_mock();
    mock.expire_on_lock = true;
    assert(submit(&mock) < 0 && mock.sends == 0 && mock.unlocks == 1);

    mock = valid_mock();
    mock.revise_on_lock = true;
    assert(submit(&mock) < 0 && mock.sends == 0 && mock.unlocks == 1);

    mock = valid_mock();
    mock.online = false;
    assert(submit(&mock) < 0 && mock.sends == 0 && mock.unlocks == 1);

    mock = valid_mock();
    mock.ready = false;
    assert(submit(&mock) < 0 && mock.sends == 0 && mock.unlocks == 1);

    edit_gate_mock_t edit = {.edit_busy = true, .publish_succeeded = true};
    assert(submit_with_edit_lease(&edit) < 0 && edit.publishes == 0 && edit.unlocks == 0);

    edit = (edit_gate_mock_t){.publish_succeeded = true};
    assert(submit_with_edit_lease(&edit) == 0 && edit.publishes == 1 && edit.unlocks == 1 &&
           !edit.edit_lease_held && !edit.edit_could_start_during_publish);

    edit = (edit_gate_mock_t){.publish_succeeded = false};
    assert(submit_with_edit_lease(&edit) < 0 && edit.publishes == 1 && edit.unlocks == 1 &&
           !edit.edit_lease_held);
    return 0;
}
