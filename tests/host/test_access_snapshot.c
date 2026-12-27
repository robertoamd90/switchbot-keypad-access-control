// SPDX-License-Identifier: GPL-3.0-only
// Public synthetic profiles only. Heap hooks apply to the production snapshot
// source, allowing every block allocation to fail without changing the codec.
#undef malloc
#undef free
#include "access_snapshot.h"
#include "maximum_profile.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static size_t allocations, live, largest, failure;
void *skac_snapshot_test_malloc(size_t size)
{
    ++allocations;
    if (size > largest)
        largest = size;
    if (failure && allocations == failure)
        return NULL;
    void *value = malloc(size);
    if (value)
        ++live;
    return value;
}
void skac_snapshot_test_free(void *value)
{
    if (value) {
        assert(live);
        --live;
    }
    free(value);
}
static access_settings_t settings, restored;
static uint8_t encoded[ACCESS_PERSIST_MAX];
typedef struct { size_t position, size; bool reject; } memory_t;
static bool write_memory(void *context, const uint8_t *data, size_t size)
{
    memory_t *memory = context;
    if (memory->reject || size > sizeof(encoded) - memory->position)
        return false;
    memcpy(encoded + memory->position, data, size);
    memory->position += size;
    return true;
}
static bool read_memory(void *context, uint8_t *data, size_t size)
{
    memory_t *memory = context;
    if (memory->reject || size > memory->size - memory->position)
        return false;
    memcpy(data, encoded + memory->position, size);
    memory->position += size;
    return true;
}
static void test_small_and_maximum(void)
{
    access_settings_init(&settings, SKAC_TARGET_ESP32);
    access_snapshot_t image = {0};
    allocations = largest = 0;
    assert(access_snapshot_capture(&image, &settings));
    assert(image.size < ACCESS_SNAPSHOT_BLOCK_SIZE && allocations == 1);
    assert(largest <= ACCESS_SNAPSHOT_BLOCK_SIZE + 3u * sizeof(void *));
    assert(!access_snapshot_capture(&image, &settings)); // no accidental replacement/leak
    assert(access_snapshot_restore(&image, SKAC_TARGET_ESP32, &restored));
    assert(!memcmp(&settings, &restored, sizeof(settings)));
    assert(!access_snapshot_restore(&image, SKAC_TARGET_ESP32C3, &restored));
    access_snapshot_free(&image);
    assert(!live && !image.first && !image.last && !image.size);

    maximum_profile(&settings, SKAC_TARGET_ESP32);
    allocations = largest = 0;
    assert(access_snapshot_capture(&image, &settings));
    assert(allocations > 1 && largest <= ACCESS_SNAPSHOT_BLOCK_SIZE + 3u * sizeof(void *));
    assert(access_snapshot_restore(&image, SKAC_TARGET_ESP32, &restored));
    assert(!memcmp(&settings, &restored, sizeof(settings)));
    memory_t memory = {0}; size_t written = 0;
    assert(access_snapshot_replay(&image, write_memory, &memory, &written));
    assert(written == image.size && memory.position == image.size);
    memory = (memory_t){.size = written};
    assert(access_snapshot_matches(&image, read_memory, &memory));
    assert(memory.position == written);
    encoded[written / 2u] ^= 1u;
    memory.position = 0;
    assert(!access_snapshot_matches(&image, read_memory, &memory));
    memory.reject = true; memory.position = 0;
    assert(!access_snapshot_matches(&image, read_memory, &memory));
    assert(!access_snapshot_replay(&image, write_memory, &memory, &written));
    access_snapshot_free(&image);
    assert(!live);
}
static void test_allocation_failures(void)
{
    maximum_profile(&settings, SKAC_TARGET_ESP32);
    access_snapshot_t before = {0};
    assert(access_snapshot_capture(&before, &settings));
    const size_t before_live = live;
    bool success = false;
    for (size_t fail = 1; fail < 100; fail++) {
        access_snapshot_t after = {0};
        allocations = 0; failure = fail;
        const bool captured = access_snapshot_capture(&after, &settings);
        if (allocations < fail) {
            assert(captured);
            access_snapshot_free(&after);
            success = true;
            break;
        }
        assert(!captured && !after.size && !after.first && !after.last);
        assert(live == before_live);
        // A partial postimage never endangers rollback; restoration must not
        // make any allocation while the allocator is still failing.
        const size_t count = allocations;
        assert(access_snapshot_restore(&before, SKAC_TARGET_ESP32, &restored));
        assert(allocations == count && !memcmp(&settings, &restored, sizeof(settings)));
    }
    failure = 0;
    assert(success);
    access_snapshot_free(&before);
    assert(!live);
}
static void test_accepted_noncanonical_padding(void)
{
    access_settings_init(&settings, SKAC_TARGET_ESP32);
    // Valid live profiles may retain ignored bytes after terminators and in
    // unused slots. Capturing either refuses before mutation or produces an
    // image that can always restore; trailing bytes are not runtime state.
    memset(settings.board.name + 1, 'x', sizeof(settings.board.name) - 1u);
    memset(settings.actions, 0x5a, sizeof(settings.actions));
    memset(settings.core.policy.credentials, 0x5a, sizeof(settings.core.policy.credentials));
    assert(access_settings_validate(&settings) == SKAC_OK);
    access_snapshot_t image = {0};
    assert(access_snapshot_capture(&image, &settings));
    assert(access_snapshot_restore(&image, SKAC_TARGET_ESP32, &restored));
    assert(access_settings_validate(&restored) == SKAC_OK && restored.revision == settings.revision);
    assert(!restored.board.configured && !restored.core.policy.credential_count &&
           !restored.core.policy.action_count);
    access_snapshot_free(&image);
    assert(!live);
}
static void test_pinned_http_preimage(void)
{
    access_settings_init(&settings, SKAC_TARGET_ESP32);
    skac_action_t *action = &settings.core.policy.actions[0];
    *action = (skac_action_t){.id = 1, .kind = SKAC_ACTION_HTTP, .http_reference = 1};
    settings.core.policy.action_count = 1;
    strcpy(settings.actions[0].name, "Synthetic request");
    char body[ACCESS_HTTP_BODY_MAX + 1u];
    memset(body, 'a', sizeof(body) - 1u);
    body[sizeof(body) - 1u] = 0;
    assert(access_http_pack(&settings.actions[0], ACCESS_HTTP_POST, 3000,
                            "https://example.invalid/", "", body));
    access_http_data_t *request = settings.actions[0].http.external;
    assert(settings.actions[0].http.is_external && request->refs == 1);

    access_settings_release(&restored);
    access_settings_t clone;
    access_settings_clone(&clone, &settings);
    assert(request->refs == 2 && clone.actions[0].http.external == request);
    access_settings_move(&restored, &clone);
    assert(!clone.revision && request->refs == 2);
    access_settings_release(&restored);

    access_snapshot_t before = {0}, after = {0};
    allocations = largest = 0;
    assert(access_snapshot_capture(&before, &settings));
    assert(request->refs == 2 && before.size > ACCESS_HTTP_BODY_MAX);
    const char *error = NULL;
    cJSON *delete = cJSON_Parse("{\"op\":\"delete_action\",\"id\":1}");
    assert(delete && access_settings_edit(&settings, delete, &error) == SKAC_OK);
    cJSON_Delete(delete);
    assert(request->refs == 1);
    failure = allocations + 1u;
    assert(!access_snapshot_capture(&after, &settings));
    const size_t count = allocations;
    assert(access_snapshot_restore(&before, SKAC_TARGET_ESP32, &settings));
    assert(allocations == count && request->refs == 2 &&
           settings.actions[0].http.external == request);
    failure = 0;

    // Replay emits the same logical bytes as the private persistence encoder.
    memory_t memory = {0};
    size_t written = 0;
    assert(access_snapshot_replay(&before, write_memory, &memory, &written));
    memory = (memory_t){.size = written};
    assert(access_snapshot_matches(&before, read_memory, &memory));
    access_snapshot_free(&before);
    assert(!live && request->refs == 1);
    const char *saved;
    access_http_unpack(&settings.actions[0], NULL, NULL, &saved);
    assert(!strcmp(saved, body));
    access_settings_release(&settings);
}

// Rollback of an edited long MQTT payload shares the saved allocation.
static void test_pinned_mqtt_preimage(void)
{
    access_settings_init(&settings, SKAC_TARGET_ESP32);
    settings.core.policy.actions[0] = (skac_action_t){.id = 1, .kind = SKAC_ACTION_MQTT, .mqtt_reference = 1};
    settings.core.policy.action_count = 1;
    strcpy(settings.actions[0].name, "Synthetic message");
    strcpy(settings.actions[0].topic, "public/test");
    char *payload = access_mqtt_payload_init(&settings.actions[0], ACCESS_MQTT_PAYLOAD_MAX);
    assert(payload);
    memset(payload, 'm', ACCESS_MQTT_PAYLOAD_MAX);
    access_http_data_t *saved = settings.actions[0].payload_external;
    access_snapshot_t before = {0};
    assert(access_snapshot_capture(&before, &settings) && saved->refs == 2);
    const char *error = NULL;
    cJSON *edit = cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"Short\",\"kind\":\"mqtt\",\"topic\":\"public/test\",\"payload\":\"x\"}");
    assert(edit && access_settings_edit(&settings, edit, &error) == SKAC_OK && saved->refs == 1);
    cJSON_Delete(edit);
    const size_t count = allocations;
    assert(access_snapshot_restore(&before, SKAC_TARGET_ESP32, &settings));
    assert(allocations == count && settings.actions[0].payload_external == saved && saved->refs == 2);
    access_snapshot_free(&before);
    assert(!live && saved->refs == 1 && strlen(access_mqtt_payload(&settings.actions[0])) == ACCESS_MQTT_PAYLOAD_MAX);
    access_settings_release(&settings);
}

static void benchmark_maximum_preview(void)
{
    maximum_profile(&settings, SKAC_TARGET_ESP32);
    cJSON *command = cJSON_Parse("{\"op\":\"action\",\"id\":32,\"name\":\"Synthetic update\",\"kind\":\"mqtt\",\"topic\":\"public/test\",\"payload\":\"fixture\"}");
    assert(command);
    const clock_t start = clock();
    size_t bytes = 0;
    for (unsigned iteration = 0; iteration < 16; iteration++) {
        access_snapshot_t before = {0}, after = {0};
        assert(access_snapshot_capture(&before, &settings));
        const char *error = NULL;
        assert(access_settings_edit(&settings, command, &error) == SKAC_OK);
        assert(access_snapshot_capture(&after, &settings));
        assert(access_snapshot_restore(&before, SKAC_TARGET_ESP32, &settings));
        bytes = before.size + after.size;
        access_snapshot_free(&before); access_snapshot_free(&after);
    }
    const double elapsed_ms = 1000.0 * (double)(clock() - start) / CLOCKS_PER_SEC / 16.0;
    printf("Synthetic host maximum preview: %.3f ms mean, %zu encoded bytes for pre/post; native latency unmeasured.\n", elapsed_ms, bytes);
    cJSON_Delete(command);
    assert(!live);
}
int main(void)
{
    test_small_and_maximum();
    test_allocation_failures();
    test_accepted_noncanonical_padding();
    test_pinned_http_preimage();
    test_pinned_mqtt_preimage();
    benchmark_maximum_preview();
    puts("PASS compact snapshots: small allocations, full capacity, replay/readback, all allocation faults and allocation-free rollback");
    return 0;
}
