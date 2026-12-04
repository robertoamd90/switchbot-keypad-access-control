#!/usr/bin/env python3
"""Exercise production SwitchBot login staging: no duplicate scratch, publish-after-success, wiping."""
from pathlib import Path
import re
import subprocess
import tempfile
from test_gpio_lifecycle import extract_function

ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "components/touch_manager/touch_manager.c").read_text()
FUNCTIONS = [
    "static void pairing_status(const char *message)",
    "static void login_worker(void *argument)",
    "esp_err_t touch_manager_login(const char *email, const char *password)",
    "esp_err_t touch_manager_logout(void)",
]

ESP_ERR = r'''
#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
'''

SHIM = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_err.h"
#include "touch_cloud.h"

#define portMAX_DELAY UINT32_MAX
#define pdPASS 1
#define ESP_LOGI(tag, ...) ((void)0)
typedef void *SemaphoreHandle_t;
typedef struct { uint8_t type, val[6]; } ble_addr_t;
static int lock_depth, mutex_token, task_result=pdPASS, scans, request_frees, nonzero_request_frees;
static size_t worker_heap_bytes; static bool counting;
static void (*task_function)(void *); static void *task_argument;
static struct {
    SemaphoreHandle_t mutex;
    bool ready, scanning, pairing, account_loading, account_ready;
    touch_cloud_session_t account;
    touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX];
    size_t device_count;
    uint64_t account_expiry;
    char pair_status[96];
} state;
'''

FAKES = r'''
static size_t request_size;
static void *count_calloc(size_t count, size_t size)
{
    if (counting) worker_heap_bytes += count * size;
    return calloc(count, size);
}
static void count_free(void *pointer)
{
    if (pointer && request_size && pointer == task_argument) {
        const uint8_t *bytes = pointer; bool zero = true;
        for (size_t i = 0; i < request_size; i++) zero &= !bytes[i];
        ++request_frees; if (!zero) ++nonzero_request_frees;
    }
    free(pointer);
}
#define calloc count_calloc
#define free count_free
static int xSemaphoreTake(SemaphoreHandle_t mutex, uint32_t wait)
{ assert(mutex == &mutex_token && wait == portMAX_DELAY && lock_depth == 0); ++lock_depth; return 1; }
static int xSemaphoreGive(SemaphoreHandle_t mutex) { assert(mutex == &mutex_token && lock_depth == 1); --lock_depth; return 1; }
static void skac_crypto_zero(void *data, size_t length) { volatile uint8_t *p = data; while (length--) *p++ = 0; }
static uint64_t now_ms(void) { return 1000; }
static bool wifi_get_sta_ip(char *ip, size_t length) { snprintf(ip, length, "192.0.2.1"); return true; }
static unsigned uxTaskGetStackHighWaterMark(void *task) { (void)task; return 0; }
static void skac_resources_task_exit(void) {}
static void vTaskDelete(void *task) { (void)task; }
static esp_err_t touch_manager_scan(void) { ++scans; return ESP_OK; }
static int xTaskCreate(void (*function)(void *), const char *name, uint32_t stack, void *argument,
                       unsigned priority, void *handle)
{
    (void)name; (void)stack; (void)priority; (void)handle;
    task_function = function; task_argument = argument; return task_result;
}
static bool is_zero(const void *data, size_t length)
{ const uint8_t *p = data; while (length--) if (*p++) return false; return true; }
static void assert_loading_unpublished(void)
{
    assert(lock_depth == 0 && state.account_loading && !state.account_ready && state.device_count == 0);
}

static enum { CLOUD_OK, LOGIN_FAILS, DEVICES_FAIL } cloud_mode;
esp_err_t touch_cloud_login(const char *email, const char *password, touch_cloud_session_t *session, const char **error)
{
    assert_loading_unpublished();
    assert(session == &state.account && !strcmp(email, "user@example.com") && !strcmp(password, "pw"));
    strcpy(session->token, "secret-token");
    if (cloud_mode == LOGIN_FAILS) { *error = "login failed"; return ESP_FAIL; }
    strcpy(session->region, "eu"); *error = NULL; return ESP_OK;
}
esp_err_t touch_cloud_devices(const touch_cloud_session_t *session,
    touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX], size_t *count, const char **error)
{
    assert_loading_unpublished();
    assert(session == &state.account && devices == state.devices && !strcmp(session->token, "secret-token"));
    // Concurrent account changes are rejected while the worker owns staging.
    assert(touch_manager_logout() == ESP_ERR_INVALID_STATE && !strcmp(session->token, "secret-token"));
    *count = 0;
    devices[0].mac[0] = 0xaa; strcpy(devices[0].name, "Front door");
    if (cloud_mode == DEVICES_FAIL) { *error = "devices failed"; return ESP_FAIL; }
    devices[1].mac[0] = 0xbb; strcpy(devices[1].name, "Garage");
    *count = 2; *error = NULL; return ESP_OK;
}
'''

CASES = r'''
static void prepare(void)
{
    memset(&state, 0, sizeof(state)); state.mutex = &mutex_token; state.ready = true;
    // A previous account must never survive a new login attempt.
    state.account_ready = true; state.device_count = 1;
    strcpy(state.account.token, "old-token"); strcpy(state.devices[0].name, "Old");
    scans = request_frees = nonzero_request_frees = 0; worker_heap_bytes = 0; task_function = NULL;
}
static void run_login(void)
{
    assert(touch_manager_login("user@example.com", "pw") == ESP_OK);
    assert(task_function == login_worker && state.account_loading && !state.account_ready && state.device_count == 0);
    assert(is_zero(&state.account, sizeof(state.account)));
    counting = true; task_function(task_argument); counting = false;
    printf("login worker heap allocations: %zu B\n", worker_heap_bytes);
    assert(worker_heap_bytes == 0);
    assert(request_frees == 1 && nonzero_request_frees == 0 && lock_depth == 0 && !state.account_loading);
}
static void assert_wiped(const char *status)
{
    assert(!state.account_ready && state.device_count == 0 && scans == 0);
    assert(is_zero(&state.account, sizeof(state.account)) && is_zero(state.devices, sizeof(state.devices)));
    assert(!strcmp(state.pair_status, status));
}

int main(void)
{
    request_size = sizeof(pair_request_t);

    prepare(); cloud_mode = CLOUD_OK; run_login();
    assert(state.account_ready && state.device_count == 2 && state.account_expiry == 601000 && scans == 1);
    assert(!strcmp(state.account.token, "secret-token") && !strcmp(state.account.region, "eu"));
    assert(!strcmp(state.devices[1].name, "Garage") && is_zero(&state.devices[2], sizeof(state.devices[2])));
    assert(touch_manager_logout() == ESP_OK && is_zero(&state.account, sizeof(state.account)) && !state.account_ready);

    prepare(); cloud_mode = LOGIN_FAILS; run_login(); assert_wiped("login failed");
    prepare(); cloud_mode = DEVICES_FAIL; run_login(); assert_wiped("devices failed");

    // Worker creation failure releases the wiped request and leaves no account.
    prepare(); task_result = 0;
    assert(touch_manager_login("user@example.com", "pw") == ESP_ERR_NO_MEM);
    assert(request_frees == 1 && nonzero_request_frees == 0 && lock_depth == 0);
    assert(!state.account_loading && !state.account_ready && state.device_count == 0);
    assert(is_zero(&state.account, sizeof(state.account)));
    task_result = pdPASS;

    // Busy states reject a second login without touching the published account.
    prepare(); state.account_loading = true;
    assert(touch_manager_login("user@example.com", "pw") == ESP_ERR_INVALID_STATE);
    assert(!strcmp(state.account.token, "old-token"));
    return 0;
}
'''


def main() -> None:
    request = re.search(r"^typedef struct \{ ble_addr_t target;.*\} pair_request_t;$", SOURCE, re.M)
    assert request, "pair_request_t missing"
    functions = "\n".join(extract_function(SOURCE, signature) for signature in FUNCTIONS)
    with tempfile.TemporaryDirectory(prefix="skac-touch-login-") as tmp:
        (Path(tmp) / "esp_err.h").write_text(ESP_ERR)
        c_path = Path(tmp) / "touch_login_staging.c"
        binary = Path(tmp) / "touch_login_staging"
        c_path.write_text(SHIM + request.group(0) + "\nesp_err_t touch_manager_logout(void);\n"
                          + FAKES + functions + CASES)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                        "-I", tmp, "-I", str(ROOT / "components/touch_manager"),
                        str(c_path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    print("PASS SwitchBot login staging without duplicate account scratch")


if __name__ == "__main__":
    main()
