#!/usr/bin/env python3
"""Exercise the driver's scan list ownership in the native Wi-Fi adapter."""
from pathlib import Path
import subprocess
import tempfile
from test_gpio_lifecycle import extract_function

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / "components/wifi_manager/wifi_manager.c").read_text()
adapter = "\n".join(extract_function(source, signature) for signature in (
    "esp_err_t wifi_scan_get_results(", "bool wifi_scan_pending(",
    "esp_err_t wifi_scan_request(", "static void run_wifi_scan("))
shim = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "wifi_manager.h"
typedef struct cJSON { int count; } cJSON;
static cJSON worker_result;
static wifi_scan_done_fn s_scan_done;
static void *s_scan_context, *s_worker_task_handle;
static int s_scan_lock;
static unsigned notifications, exports, completions;
#define WIFI_WORK_SCAN 16u
#define portENTER_CRITICAL(lock) assert(++*(lock)==1)
#define portEXIT_CRITICAL(lock) assert(--*(lock)==0)
static void queue_wifi_work(unsigned bits) {
    assert(!s_scan_lock && bits==WIFI_WORK_SCAN); ++notifications;
}
static esp_err_t worker_error;
esp_err_t wifi_scan_export(cJSON **out) {
    assert(!s_scan_lock && wifi_scan_pending());
    *out=worker_error==ESP_OK ? &worker_result : NULL; ++exports;
    return worker_error;
}
static void complete(void *context, esp_err_t err, cJSON *out) {
    assert(context==&worker_result && !s_scan_lock && err==worker_error);
    assert(out==(err==ESP_OK ? &worker_result : NULL));
    assert(wifi_scan_request(complete, NULL)==ESP_ERR_INVALID_STATE);
    ++completions;
}
#define ESP_ERR_WIFI_STATE 77
typedef struct { uint8_t ssid[33]; int rssi; } wifi_ap_record_t;
static int remaining, read_count, clear_calls, start_error, count_error, fail_at;
static esp_err_t esp_wifi_scan_start(void *config, bool block) {
    assert(!config && block); return start_error;
}
static esp_err_t esp_wifi_scan_get_ap_num(uint16_t *n) {
    *n = remaining; return count_error;
}
static esp_err_t esp_wifi_scan_get_ap_record(wifi_ap_record_t *record) {
    if (fail_at && read_count + 1 == fail_at) return ESP_FAIL;
    assert(remaining > 0); --remaining; ++read_count;
    memset(record->ssid, 'X', sizeof(record->ssid)); record->rssi = -read_count;
    return ESP_OK;
}
static esp_err_t esp_wifi_clear_ap_list(void) {
    ++clear_calls; remaining = 0; return ESP_OK;
}
'''
cases = r'''
int main(void) {
    assert(wifi_scan_request(NULL,NULL)==ESP_ERR_INVALID_ARG);
    assert(wifi_scan_request(complete,NULL)==ESP_FAIL && !wifi_scan_pending());
    s_worker_task_handle=&notifications;
    for(unsigned i=0;i<3;i++){
        worker_error=i==1 ? ESP_FAIL : ESP_OK;
        assert(wifi_scan_request(complete,&worker_result)==ESP_OK && wifi_scan_pending());
        assert(wifi_scan_request(complete,NULL)==ESP_ERR_INVALID_STATE);
        assert(notifications==i+1 && exports==i && completions==i);
        run_wifi_scan();
        assert(!wifi_scan_pending() && !s_scan_context && exports==i+1 && completions==i+1);
    }
    wifi_scan_entry_t entries[2]; int n = -1;
    remaining = 3;
    assert(wifi_scan_get_results(entries, 2, &n) == ESP_OK && n == 2);
    assert(entries[1].rssi == -2 && strlen(entries[0].ssid) == 32);
    assert(!remaining && clear_calls == 1);
    remaining = 2; read_count = 0; fail_at = 2;
    assert(wifi_scan_get_results(entries, 2, &n) == ESP_FAIL && n == 0);
    assert(!remaining && clear_calls == 2);
    remaining = 1; count_error = ESP_FAIL;
    assert(wifi_scan_get_results(entries, 2, &n) == ESP_FAIL && n == 0);
    assert(!remaining && clear_calls == 3);
    count_error = fail_at = 0;
    assert(wifi_scan_get_results(entries, 2, &n) == ESP_OK && n == 0);
    remaining = 1;
    assert(wifi_scan_get_results(entries, 2, &n) == ESP_OK && n == 1);
    start_error = ESP_ERR_WIFI_STATE;
    assert(wifi_scan_get_results(entries, 2, &n) == ESP_ERR_INVALID_STATE && n == 0);
    assert(clear_calls == 3);
}
'''
with tempfile.TemporaryDirectory() as temp:
    source = Path(temp, "scan.c")
    source.write_text(shim + adapter + cases)
    exe = Path(temp, "scan")
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-I", str(ROOT / "components/wifi_manager/include"),
                    "-I", str(ROOT / "tests/host/web_shim"), str(source), "-o", str(exe)], check=True)
    subprocess.run([exe], check=True)
