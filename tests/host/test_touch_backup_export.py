#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the real reference-only Touch backup exporter with synthetic state."""
from pathlib import Path
import subprocess
import sys
import tempfile

from test_gpio_lifecycle import extract_function

ROOT = Path(__file__).resolve().parents[2]
TOUCH = ROOT / "components/touch_manager"
SOURCE = (TOUCH / "touch_manager.c").read_text()
STATE = SOURCE[SOURCE.index("#define NEARBY_MAX"):SOURCE.index("} state;") + len("} state;")]
ADAPTER = "\n".join(extract_function(SOURCE, signature) for signature in (
    "static void address_string(", "cJSON *touch_manager_export_backup("))

PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "touch_manager.h"
#include "touch_cloud.h"
#include "touch_store.h"
#include "skac_touch.h"

typedef void *SemaphoreHandle_t;
typedef struct { uint8_t type, val[6]; } ble_addr_t;
#define CONFIG_BT_NIMBLE_MAX_CONNECTIONS 3
#define portMAX_DELAY 99
static bool locked;
static unsigned takes, gives;
static bool mutate_snapshot_on_give;
static void mutate_record(void);
static void xSemaphoreTake(SemaphoreHandle_t mutex, int timeout)
{ assert(mutex && !locked && timeout == portMAX_DELAY); locked = true; ++takes; }
static void xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex && locked);
    locked = false;
    ++gives;
    if (mutate_snapshot_on_give) {
        mutate_record();
        mutate_snapshot_on_give = false;
    }
}
'''

POST_STATE = r'''
static void mutate_record(void)
{
    memset(state.keypads[0].record.mac, 0x11, sizeof(state.keypads[0].record.mac));
    strcpy(state.keypads[0].record.name, "Changed after snapshot");
    state.keypads[0].record.generation = 99;
}
'''

TEST = r'''
typedef union { max_align_t align; size_t bytes; } block_t;
static size_t live, calls, fail_at;
static void *tracked_malloc(size_t size)
{
    assert(!locked); /* All JSON allocation/serialization must happen after snapshot unlock. */
    if (++calls == fail_at) return NULL;
    block_t *block = malloc(sizeof(*block) + size);
    assert(block);
    block->bytes = size;
    live += size;
    return block + 1;
}
static void tracked_free(void *ptr)
{
    if (!ptr) return;
    block_t *block = (block_t *)ptr - 1;
    assert(live >= block->bytes);
    live -= block->bytes;
    free(block);
}
static char *wire(cJSON *root)
{
    assert(root);
    char *result = cJSON_PrintUnformatted(root);
    assert(result);
    cJSON_Delete(root);
    return result;
}
static void test_cold_default(void)
{
    state.mutex = NULL;
    char *result = wire(touch_manager_export_backup());
    assert(!strcmp(result, "{\"paired\":false,\"paired_name\":\"Keypad Touch\",\"keypads\":[]}"));
    cJSON_free(result);
    assert(!takes && !gives && !locked);
}
static void test_exact_ordered_metadata(void)
{
    state.mutex = &state;
    state.keypad_count = 2;
    const uint8_t first_mac[6] = {1, 2, 3, 4, 5, 6};
    const uint8_t second_mac[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    memcpy(state.keypads[0].record.mac, first_mac, sizeof(first_mac));
    memcpy(state.keypads[1].record.mac, second_mac, sizeof(second_mac));
    strcpy(state.keypads[0].record.name, "Front door");
    strcpy(state.keypads[1].record.name, "Garage");
    state.keypads[0].record.generation = 17;
    state.keypads[1].record.generation = 42;
    /* Populate runtime only fields that must never appear in a reference backup. */
    memset(state.keypads[0].record.key, 0xA5, sizeof(state.keypads[0].record.key));
    state.keypads[0].connected = true;
    state.keypads[0].rejected = 99;
    state.account.token[0] = 's';
    state.pair_status[0] = 'p';

    const char *expected = "{\"paired\":true,\"paired_name\":\"Front door\",\"keypads\":["
        "{\"id\":\"06:05:04:03:02:01\",\"address\":\"06:05:04:03:02:01\","
        "\"name\":\"Front door\",\"model\":\"SwitchBot Keypad Touch\",\"generation\":17},"
        "{\"id\":\"FF:EE:DD:CC:BB:AA\",\"address\":\"FF:EE:DD:CC:BB:AA\","
        "\"name\":\"Garage\",\"model\":\"SwitchBot Keypad Touch\",\"generation\":42}]}";
    mutate_snapshot_on_give = true;
    char *result = wire(touch_manager_export_backup());
    assert(!strcmp(result, expected));
    assert(!strstr(result, "communication_key") && !strstr(result, "connected") &&
           !strstr(result, "rejected") && !strstr(result, "token") && !strstr(result, "pair_status"));
    cJSON_free(result);
    assert(!strcmp(state.keypads[0].record.name, "Changed after snapshot") &&
           state.keypads[0].record.generation == 99 && state.keypads[0].record.mac[0] == 0x11);
    assert(!locked && takes == gives && takes == 1);
}
static void test_allocation_failures_unlock_and_clean(void)
{
    calls = 0;
    cJSON *baseline = touch_manager_export_backup();
    assert(baseline && !locked);
    const size_t allocations = calls;
    cJSON_Delete(baseline);
    assert(!live);
    for (fail_at = 1; fail_at <= allocations; ++fail_at) {
        calls = 0;
        const unsigned before_gives = gives;
        assert(!touch_manager_export_backup());
        assert(!locked && gives == before_gives + 1 && !live);
    }
    fail_at = 0;
}
int main(void)
{
    cJSON_Hooks hooks = {tracked_malloc, tracked_free};
    cJSON_InitHooks(&hooks);
    test_cold_default();
    test_exact_ordered_metadata();
    test_allocation_failures_unlock_and_clean();
    cJSON_InitHooks(NULL);
    puts("PASS exact Touch backup metadata, cold default, lock boundary and OOM cleanup");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="skac-touch-backup-") as temp_dir:
    temp = Path(temp_dir)
    source = temp / "touch_backup.c"
    executable = temp / "touch_backup"
    json = Path(sys.argv[1]) / "cJSON"
    source.write_text(PRELUDE + STATE + POST_STATE + ADAPTER + TEST)
    includes = [TOUCH, TOUCH / "include", ROOT / "components/skac_config/include",
                ROOT / "components/skac_crypto/include", ROOT / "components/skac_touch/include",
                ROOT / "tests/host/web_shim", json]
    subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-deprecated-declarations",
         "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
         *["-I" + str(path) for path in includes], str(source), str(json / "cJSON.c"),
         "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
