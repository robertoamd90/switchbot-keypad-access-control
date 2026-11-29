#!/usr/bin/env python3
"""Exercise the driver's scan list ownership in the native Wi-Fi adapter."""
from pathlib import Path
import subprocess
import tempfile
from test_gpio_lifecycle import extract_function

ROOT = Path(__file__).resolve().parents[2]
adapter = extract_function((ROOT / "components/wifi_manager/wifi_manager.c").read_text(),
                           "esp_err_t wifi_scan_get_results(")
shim = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "wifi_manager.h"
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
