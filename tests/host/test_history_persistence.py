#!/usr/bin/env python3
"""Fault-inject the native history administration and flush paths."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
history = root / "components/access_history"
native = (history / "access_history_native.c").read_text()
native = (native[native.index("#define HISTORY_QUEUE"):native.index("static void worker(")] +
          native[native.index("bool access_history_record("):native.index("cJSON *access_history_export_for(")])

mocks = r'''
#include "access_history.h"
#include "skac_config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {ESP_OK, ESP_FAIL, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_ARG, ESP_ERR_NO_MEM, ESP_ERR_NVS_NOT_FOUND};
enum {NVS_READONLY, NVS_READWRITE, MALLOC_CAP_8BIT, portMAX_DELAY, pdTRUE};
enum operation {NONE, OPEN, BLOB, ERASE, RETENTION, SERIAL, COMMIT};
typedef int esp_err_t;
typedef int nvs_handle_t;
typedef bool *SemaphoreHandle_t;
typedef int QueueHandle_t;
typedef struct {size_t free_entries;} nvs_stats_t;

static bool mutex, io;
static uint64_t clock_ms = 100;
static access_history_record_t pending[8];
static size_t pending_count;
static enum operation failure;
static unsigned writes, erases, saved_retention;
static uint64_t saved_slots[ACCESS_HISTORY_MAX];

static void xSemaphoreTake(SemaphoreHandle_t lock, int timeout)
{ assert(timeout == portMAX_DELAY && !*lock); *lock = true; }
static void xSemaphoreGive(SemaphoreHandle_t lock)
{ assert(*lock); *lock = false; }
static int xQueueSend(QueueHandle_t queue, const access_history_record_t *record, int timeout)
{
    assert(queue == 1 && !timeout && pending_count < 8);
    pending[pending_count++] = *record;
    return pdTRUE;
}
static int xQueueReceive(QueueHandle_t queue, access_history_record_t *record, int timeout)
{
    assert(queue == 1 && !timeout && mutex);
    if(!pending_count)return 0;
    *record = pending[0];
    memmove(pending, pending + 1, --pending_count * sizeof(*pending));
    return pdTRUE;
}
static uint64_t esp_timer_get_time(void) { return clock_ms * 1000; }
static size_t heap_caps_get_free_size(int caps) { assert(caps == MALLOC_CAP_8BIT); return 100000; }
static size_t heap_caps_get_largest_free_block(int caps) { return heap_caps_get_free_size(caps); }
static esp_err_t nvs_get_stats(const char *partition, nvs_stats_t *out)
{ assert(io && !strcmp(partition, "config")); out->free_entries = 3000; return ESP_OK; }
static esp_err_t nvs_open_from_partition(const char *partition, const char *ns, int mode, nvs_handle_t *out)
{
    assert(io && !strcmp(partition, "config"));
    if(mode == NVS_READONLY){ assert(!strcmp(ns, "access")); return ESP_ERR_NVS_NOT_FOUND; }
    assert(mutex && !strcmp(ns, "history"));
    *out = 1;
    return failure == OPEN ? ESP_FAIL : ESP_OK;
}
static esp_err_t nvs_get_blob(nvs_handle_t nvs, const char *key, void *out, size_t *size)
{ (void)nvs; (void)key; (void)out; (void)size; abort(); }
static void nvs_close(nvs_handle_t nvs) { assert(nvs == 1 && mutex && io); }
static unsigned parse_slot(const char *key)
{
    unsigned slot;
    assert(sscanf(key, "r%u", &slot) == 1 && slot < ACCESS_HISTORY_MAX);
    return slot;
}
static esp_err_t nvs_set_blob(nvs_handle_t nvs, const char *key, const void *value, size_t size)
{
    access_history_record_t record;
    assert(nvs == 1 && mutex && io && access_history_record_decode(value, size, &record));
    if(failure == BLOB)return ESP_FAIL;
    saved_slots[parse_slot(key)] = record.history_id;
    ++writes;
    return ESP_OK;
}
static esp_err_t nvs_erase_key(nvs_handle_t nvs, const char *key)
{
    assert(nvs == 1 && mutex && io);
    if(failure == ERASE)return ESP_FAIL;
    saved_slots[parse_slot(key)] = 0;
    ++erases;
    return ESP_OK;
}
static esp_err_t nvs_set_u32(nvs_handle_t nvs, const char *key, uint32_t value)
{
    assert(nvs == 1 && mutex && io && !strcmp(key, "retention"));
    if(failure == RETENTION)return ESP_FAIL;
    saved_retention = value;
    return ESP_OK;
}
static esp_err_t nvs_set_u64(nvs_handle_t nvs, const char *key, uint64_t value)
{ assert(nvs == 1 && mutex && io && !strcmp(key, "serial") && value); return failure == SERIAL ? ESP_FAIL : ESP_OK; }
static esp_err_t nvs_commit(nvs_handle_t nvs)
{ assert(nvs == 1 && mutex && io); return failure == COMMIT ? ESP_FAIL : ESP_OK; }
'''

checks = r'''
static access_history_record_t event(uint64_t seq, uint64_t keypad, uint64_t uptime)
{
    return (access_history_record_t){
        .boot_id=1,.sequence=seq,.keypad=keypad,.uptime_ms=uptime,.generation=1,.method=1,
    };
}
static void setup(void)
{
    memset(&history, 0, sizeof(history));
    memset(saved_slots, 0, sizeof(saved_slots));
    history.mutex = &mutex;
    history.io = &io;
    history.queue = 1;
    history.ready = true;
    history.ring = malloc(access_history_ring_bytes(64));
    assert(history.ring);
    access_history_ring_init(history.ring, 64);
    for(unsigned i=1;i<=40;i++){
        const access_history_record_t record = event(i, 1 + (i % 2), i);
        assert(access_history_ring_append(history.ring, &record));
    }
    history.dirty = true;
    assert(access_history_flush() == ESP_OK && writes == 40);
    writes = 0;
}
static void teardown(void)
{
    assert(!mutex && !io && !pending_count);
    free(history.ring);
    writes = erases = 0;
}
static void failed_edit(enum operation fault, bool resize, uint64_t keypad)
{
    setup();
    access_history_ring_t *const original = history.ring;
    const access_history_record_t unflushed = event(41, 2, 91);
    const access_history_record_t queued = event(42, 1, 92);
    assert(access_history_ring_append(original, &unflushed));
    history.dirty = true;
    assert(access_history_record(&queued));
    const size_t size = access_history_ring_bytes(64);
    void *copy = malloc(size);
    assert(copy);
    memcpy(copy, original, size);

    failure = fault;
    assert((resize ? access_history_configure(32) : access_history_clear(keypad)) == ESP_FAIL);
    assert(history.ring == original && !memcmp(history.ring, copy, size));
    assert(history.dirty && history.storage_error && history.persisted == 40 && pending_count == 1);
    assert(!history.clear_all && !history.clears[0].keypad && history.slots[1] == 1);
    free(copy);

    failure = NONE;
    writes = erases = 0;
    assert(access_history_flush() == ESP_OK);
    assert(writes == 2 && !erases && saved_retention == 64);
    assert(!history.dirty && !history.storage_error && history.ring->count == 42);
    assert(history.ring->records[41].sequence == 42);
    teardown();
}
int main(void)
{
    for(enum operation op=OPEN;op<=COMMIT;op++){
        failed_edit(op, true, 0);
        failed_edit(op, false, 1);
        if(op != BLOB)failed_edit(op, false, 0);
    }

    setup();
    failure = ERASE;
    assert(access_history_clear(0) == ESP_FAIL && history.ring->count == 40 && !history.dirty);
    failure = NONE;
    assert(access_history_flush() == ESP_OK && !writes && !erases && history.storage_error);
    teardown();

    setup();
    const access_history_record_t stale = event(41, 1, 99);
    const access_history_record_t other = event(42, 2, 99);
    assert(access_history_record(&stale) && access_history_record(&other));
    assert(access_history_clear(1) == ESP_OK && history.ring->count == 20 && erases == 20);
    const access_history_record_t fresh = event(43, 1, 101);
    assert(access_history_record(&fresh));
    assert(access_history_flush() == ESP_OK && history.ring->count == 22 && writes == 2);
    assert(history.ring->records[20].sequence == 42 && history.ring->records[21].sequence == 43);
    teardown();

    setup();
    assert(access_history_configure(32) == ESP_OK);
    assert(history.ring->count == 32 && history.ring->records[0].history_id == 9);
    assert(saved_retention == 32 && erases == 8 && !writes);
    teardown();
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="skac-history-persistence-") as directory:
    source = Path(directory) / "persistence.c"
    executable = source.with_suffix("")
    source.write_text(mocks + native + checks)
    config = root / "components/skac_config"
    subprocess.run(
        [os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
         "-I" + str(history / "include"), "-I" + str(config / "include"),
         str(source), str(history / "access_history.c"), str(config / "skac_config.c"),
         "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
