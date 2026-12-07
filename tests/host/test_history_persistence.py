#!/usr/bin/env python3
"""Fault-inject the native flash-backed history against a synthetic NVS slot store."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
history = root / "components/access_history"
native = (history / "access_history_native.c").read_text()
native = native[native.index("#define HISTORY_QUEUE"):native.index("// Page JSON is streamed")]

mocks = r'''
#include "access_history.h"
#include "skac_config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {ESP_OK, ESP_FAIL, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_ARG, ESP_ERR_NO_MEM, ESP_ERR_NVS_NOT_FOUND};
enum {NVS_READONLY, NVS_READWRITE, portMAX_DELAY, pdTRUE, pdPASS};
enum operation {NONE, OPEN, BLOB, ERASE, RETENTION, SERIAL, COMMIT};
typedef int esp_err_t;
typedef int nvs_handle_t;
typedef bool *SemaphoreHandle_t;
typedef int QueueHandle_t;
typedef struct {size_t free_entries;} nvs_stats_t;
#define pdMS_TO_TICKS(ms) (ms)

static bool lock;
static uint64_t clock_ms = 100;
static access_history_record_t pending[8];
static size_t pending_count;
static enum operation failure;
static unsigned writes, erases;
static uint8_t store[ACCESS_HISTORY_MAX][ACCESS_HISTORY_RECORD_WIRE_SIZE];
static bool present[ACCESS_HISTORY_MAX];
static uint32_t saved_retention;
static uint64_t saved_serial;
static bool has_retention, has_serial;

static SemaphoreHandle_t xSemaphoreCreateMutex(void) { return &lock; }
static QueueHandle_t xQueueCreate(unsigned n, size_t size) { assert(n == 8 && size == sizeof(access_history_record_t)); return 1; }
static int xTaskCreate(void (*task)(void *), const char *name, unsigned stack, void *arg, unsigned priority, void *handle)
{ (void)task; (void)name; (void)stack; (void)arg; (void)priority; (void)handle; return pdPASS; }
static void vTaskDelay(unsigned ticks) { (void)ticks; abort(); }
static void xSemaphoreTake(SemaphoreHandle_t held, int timeout)
{ assert(timeout == portMAX_DELAY && !*held); *held = true; }
static void xSemaphoreGive(SemaphoreHandle_t held)
{ assert(*held); *held = false; }
static int xQueueSend(QueueHandle_t queue, const access_history_record_t *record, int timeout)
{
    assert(queue == 1 && !timeout);
    if(pending_count == 8)return 0;
    pending[pending_count++] = *record;
    return pdTRUE;
}
static int xQueuePeek(QueueHandle_t queue, access_history_record_t *record, int timeout)
{
    assert(queue == 1 && !timeout && lock);
    if(!pending_count)return 0;
    *record = pending[0];
    return pdTRUE;
}
static int xQueueReceive(QueueHandle_t queue, access_history_record_t *record, int timeout)
{
    assert(queue == 1 && !timeout && lock && pending_count);
    *record = pending[0];
    memmove(pending, pending + 1, --pending_count * sizeof(*pending));
    return pdTRUE;
}
static unsigned uxQueueMessagesWaiting(QueueHandle_t queue) { assert(queue == 1); return (unsigned)pending_count; }
static uint64_t esp_timer_get_time(void) { return clock_ms * 1000; }
static esp_err_t nvs_get_stats(const char *partition, nvs_stats_t *out)
{ assert(!strcmp(partition, "config")); out->free_entries = 3000; return ESP_OK; }
static esp_err_t nvs_open_from_partition(const char *partition, const char *ns, int mode, nvs_handle_t *out)
{
    assert(!strcmp(partition, "config"));
    if(mode == NVS_READONLY && !strcmp(ns, "access"))return ESP_ERR_NVS_NOT_FOUND;
    assert(!strcmp(ns, "history"));
    if(mode == NVS_READWRITE)assert(lock);
    *out = 1;
    return failure == OPEN ? ESP_FAIL : ESP_OK;
}
static unsigned parse_slot(const char *key)
{
    unsigned slot;
    assert(sscanf(key, "r%u", &slot) == 1 && slot < ACCESS_HISTORY_MAX);
    return slot;
}
static esp_err_t nvs_get_blob(nvs_handle_t nvs, const char *key, void *out, size_t *size)
{
    assert(nvs == 1 && out && *size == ACCESS_HISTORY_RECORD_WIRE_SIZE);
    const unsigned slot = parse_slot(key);
    if(!present[slot])return ESP_ERR_NVS_NOT_FOUND;
    memcpy(out, store[slot], ACCESS_HISTORY_RECORD_WIRE_SIZE);
    return ESP_OK;
}
static esp_err_t nvs_get_u32(nvs_handle_t nvs, const char *key, uint32_t *out)
{ assert(nvs == 1 && !strcmp(key, "retention")); if(!has_retention)return ESP_ERR_NVS_NOT_FOUND; *out = saved_retention; return ESP_OK; }
static esp_err_t nvs_get_u64(nvs_handle_t nvs, const char *key, uint64_t *out)
{ assert(nvs == 1 && !strcmp(key, "serial")); if(!has_serial)return ESP_ERR_NVS_NOT_FOUND; *out = saved_serial; return ESP_OK; }
static void nvs_close(nvs_handle_t nvs) { assert(nvs == 1); }
static esp_err_t nvs_set_blob(nvs_handle_t nvs, const char *key, const void *value, size_t size)
{
    access_history_record_t record;
    assert(nvs == 1 && lock && access_history_record_decode(value, size, &record));
    const unsigned slot = parse_slot(key);
    assert(record.history_id % ACCESS_HISTORY_MAX == slot);
    if(failure == BLOB)return ESP_FAIL;
    memcpy(store[slot], value, size);
    present[slot] = true;
    ++writes;
    return ESP_OK;
}
static esp_err_t nvs_erase_key(nvs_handle_t nvs, const char *key)
{
    assert(nvs == 1 && lock);
    if(failure == ERASE)return ESP_FAIL;
    const unsigned slot = parse_slot(key);
    if(!present[slot])return ESP_ERR_NVS_NOT_FOUND;
    present[slot] = false;
    ++erases;
    return ESP_OK;
}
static esp_err_t nvs_set_u32(nvs_handle_t nvs, const char *key, uint32_t value)
{
    assert(nvs == 1 && lock && !strcmp(key, "retention"));
    if(failure == RETENTION)return ESP_FAIL;
    saved_retention = value; has_retention = true;
    return ESP_OK;
}
static esp_err_t nvs_set_u64(nvs_handle_t nvs, const char *key, uint64_t value)
{
    assert(nvs == 1 && lock && !strcmp(key, "serial"));
    if(failure == SERIAL)return ESP_FAIL;
    saved_serial = value; has_serial = true;
    return ESP_OK;
}
static esp_err_t nvs_commit(nvs_handle_t nvs)
{ assert(nvs == 1 && lock); return failure == COMMIT ? ESP_FAIL : ESP_OK; }
'''

checks = r'''
static access_history_record_t event(uint64_t seq, uint64_t keypad, uint64_t uptime)
{
    return (access_history_record_t){
        .boot_id=1,.sequence=seq,.keypad=keypad,.uptime_ms=uptime,.generation=1,.method=1,
    };
}
static size_t stored(void)
{
    size_t n = 0;
    for(unsigned i=0;i<ACCESS_HISTORY_MAX;i++)n += present[i];
    return n;
}
static access_history_record_t slot_record(uint64_t id)
{
    access_history_record_t record;
    assert(present[id % ACCESS_HISTORY_MAX]);
    assert(access_history_record_decode(store[id % ACCESS_HISTORY_MAX], ACCESS_HISTORY_RECORD_WIRE_SIZE, &record));
    assert(record.history_id == id && history.slots[id % ACCESS_HISTORY_MAX] == id);
    return record;
}
static void reboot(void)
{
    memset(&history, 0, sizeof(history));
    pending_count = 0;
    assert(access_history_start() == ESP_OK && history.ready && !lock);
}
static void fill(uint64_t first, uint64_t last)
{
    for(uint64_t i=first;i<=last;i++){
        const access_history_record_t record = event(i, 1 + (i % 2), i);
        assert(access_history_record(&record));
        if(pending_count == 8 || i == last)assert(access_history_flush() == ESP_OK);
    }
}
int main(void)
{
    reboot();
    assert(history.retention == 32 && !history.serial && !history.storage_error);
    assert(access_history_flush() == ESP_OK && !writes);

    // Records persist in arrival order; the window keeps only the newest 32 slots.
    fill(1, 40);
    assert(writes == 40 && erases == 8 && stored() == 32 && saved_serial == 40 && history.serial == 40);
    assert(slot_record(40).sequence == 40 && slot_record(9).sequence == 9 && !present[8] && !history.slots[8]);

    // A failed slot write keeps the record queued: the queue is the retry buffer.
    for(enum operation op=OPEN;op<=BLOB;op++){
        const uint64_t before = history.serial;
        const access_history_record_t a = event(before + 1, 2, before + 1), b = event(before + 2, 1, before + 2);
        assert(access_history_record(&a) && access_history_record(&b));
        failure = op; writes = erases = 0;
        assert(access_history_flush() == ESP_FAIL && history.storage_error);
        assert(pending_count == 2 && history.serial == before && !writes && !erases && saved_serial == before);
        failure = NONE;
        assert(access_history_flush() == ESP_OK && !history.storage_error && !pending_count);
        assert(writes == 2 && erases == 2 && history.serial == before + 2 && saved_serial == before + 2 && stored() == 32);
        assert(slot_record(before + 1).sequence == before + 1 && slot_record(before + 2).sequence == before + 2);
    }

    // Records written before a later failure stay persisted and dequeued.
    for(enum operation op=ERASE;op<=COMMIT;op++){
        if(op == RETENTION)continue; // Ordinary persistence never rewrites retention.
        reboot();
        const uint64_t before = history.serial;
        const access_history_record_t record = event(before + 1, 2, before + 1);
        assert(access_history_record(&record));
        failure = op; writes = 0;
        assert(access_history_flush() == ESP_FAIL && history.storage_error && !pending_count);
        assert(writes == 1 && history.serial == before + 1 && slot_record(before + 1).sequence == before + 1);
        failure = NONE;
        const access_history_record_t next = event(before + 2, 2, before + 2);
        assert(access_history_record(&next) && access_history_flush() == ESP_OK && !history.storage_error);
        assert(saved_serial == before + 2 && stored() == 32);
    }

    // Reboot restores the index and serial from flash only.
    reboot();
    const uint64_t serial = history.serial;
    assert(stored() == 32 && !history.storage_error);
    uint8_t order[ACCESS_HISTORY_MAX];
    assert(access_history_retained(history.slots, history.serial, history.retention, order) == 32);
    assert(order[0] == serial % ACCESS_HISTORY_MAX);
    // A corrupt slot is reported and not indexed.
    store[serial % ACCESS_HISTORY_MAX][30] ^= 1;
    reboot();
    assert(history.storage_error && !history.slots[serial % ACCESS_HISTORY_MAX] && history.serial == serial);
    store[serial % ACCESS_HISTORY_MAX][30] ^= 1;
    reboot();
    assert(!history.storage_error && history.slots[serial % ACCESS_HISTORY_MAX] == serial);
    // An interrupted batch can leave the serial key behind the newest slot.
    saved_serial = serial - 3;
    reboot();
    assert(history.serial == serial);

    // A keypad clear erases only that source and drops its older queued records.
    clock_ms = 1000;
    const access_history_record_t stale = event(500, 1, 999), other = event(501, 2, 999);
    assert(access_history_record(&stale) && access_history_record(&other));
    size_t first_keypad = 0;
    for(unsigned i=0;i<ACCESS_HISTORY_MAX;i++)if(history.slots[i])first_keypad += slot_record(history.slots[i]).keypad == 1;
    assert(first_keypad > 0 && first_keypad < 32);
    erases = writes = 0;
    assert(access_history_clear(1) == ESP_OK && erases == first_keypad && stored() == 32 - first_keypad && saved_serial == serial);
    for(unsigned i=0;i<ACCESS_HISTORY_MAX;i++)if(history.slots[i])assert(slot_record(history.slots[i]).keypad == 2);
    const access_history_record_t fresh = event(502, 1, 1001);
    assert(access_history_record(&fresh) && access_history_flush() == ESP_OK && writes == 2);
    assert(slot_record(serial + 1).sequence == 501 && slot_record(serial + 2).sequence == 502);
    // A failed clear leaves no cutoff installed.
    failure = ERASE;
    assert(access_history_clear(2) == ESP_FAIL && history.storage_error && history.clears[1].keypad != 2);
    failure = NONE;

    // Retention changes prune flash; a failed retention write changes nothing.
    reboot();
    fill(600, 700);
    assert(stored() == 32);
    assert(access_history_configure(64) == ESP_OK && saved_retention == 64 && history.retention == 64);
    fill(701, 740);
    assert(stored() == 64);
    failure = RETENTION; erases = 0;
    assert(access_history_configure(32) == ESP_FAIL && history.retention == 64 && !erases && stored() == 64);
    failure = NONE;
    assert(access_history_configure(32) == ESP_OK && erases == 32 && stored() == 32 && saved_retention == 32);
    reboot();
    assert(history.retention == 32 && stored() == 32);
    assert(access_history_configure(48) == ESP_ERR_INVALID_ARG);

    // A full clear keeps the serial monotonic.
    const uint64_t last = history.serial;
    assert(access_history_clear(0) == ESP_OK && !stored() && saved_serial == last);
    reboot();
    assert(history.serial == last);
    clock_ms = 5000;
    fill(800, 800);
    assert(history.serial == last + 1 && slot_record(last + 1).sequence == 800);

    // A full queue drops instead of blocking the caller.
    for(unsigned i=0;i<8;i++){const access_history_record_t r = event(900 + i, 2, 6000); assert(access_history_record(&r));}
    const access_history_record_t overflow = event(999, 2, 6000);
    assert(!access_history_record(&overflow) && history.dropped == 1);
    assert(access_history_flush() == ESP_OK && !pending_count);
    assert(!lock);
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
         "-Wno-unused-function",
         "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
         "-I" + str(history / "include"), "-I" + str(config / "include"),
         str(source), str(history / "access_history.c"), str(config / "skac_config.c"),
         "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
