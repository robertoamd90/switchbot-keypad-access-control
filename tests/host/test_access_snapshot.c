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
    assert(largest <= ACCESS_SNAPSHOT_BLOCK_SIZE + 2u * sizeof(void *));
    assert(!access_snapshot_capture(&image, &settings)); // no accidental replacement/leak
    assert(access_snapshot_restore(&image, SKAC_TARGET_ESP32, &restored));
    assert(!memcmp(&settings, &restored, sizeof(settings)));
    assert(!access_snapshot_restore(&image, SKAC_TARGET_ESP32C3, &restored));
    access_snapshot_free(&image);
    assert(!live && !image.first && !image.last && !image.size);

    maximum_profile(&settings, SKAC_TARGET_ESP32);
    allocations = largest = 0;
    assert(access_snapshot_capture(&image, &settings));
    assert(allocations > 1 && largest <= ACCESS_SNAPSHOT_BLOCK_SIZE + 2u * sizeof(void *));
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
    benchmark_maximum_preview();
    puts("PASS compact snapshots: small allocations, full capacity, replay/readback, all allocation faults and allocation-free rollback");
    return 0;
}
