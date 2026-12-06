#!/usr/bin/env python3
"""Exercise native NTP settings and lifecycle with fake NVS and SDK calls."""
from pathlib import Path
import subprocess
import tempfile
from test_gpio_lifecycle import extract_function

root = Path(__file__).resolve().parents[2]
wifi = (root / "components/wifi_manager/wifi_manager.c").read_text()
adapter = "\n".join(extract_function(wifi, signature) for signature in (
    "static bool ntp_server_valid(",
    "static esp_err_t wifi_ntp_read(",
    "esp_err_t wifi_ntp_save(",
    "static esp_err_t ntp_set_server_on_tcpip(",
    "static void wifi_ntp_update(bool reconnect)\n{",
    "static bool timezone_valid(",
    "static esp_err_t wifi_timezone_read(",
    "static void timezone_apply(",
    "esp_err_t wifi_timezone_save(",
))
shim = r'''
#include "wifi_manager.h"
#include <arpa/inet.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#define ESP_ERR_NVS_NOT_FOUND 75
#define ESP_LOGW(tag, ...) ((void)(tag))
#define TAG "wifi"
#define NVS_READONLY 0
#define NVS_READWRITE 1
''' + "\n".join(line for line in wifi.splitlines() if line.startswith(("#define NTP_", "#define TIMEZONE_"))) + r'''
typedef int nvs_handle_t;
static const unsigned WIFI_WORK_NTP_CONFIG = 8;
static wifi_status_t s_status = WIFI_STATUS_NOT_CONFIG;
static char saved[NTP_SERVER_SIZE], pending[NTP_SERVER_SIZE], s_ntp_active[NTP_SERVER_SIZE];
static char tz_saved[TIMEZONE_SIZE], tz_pending[TIMEZONE_SIZE];
static unsigned scheduled, inits, starts;
static bool fail_commit, fail_init, in_tcpip;
static const char *sdk_server;
static esp_err_t nvs_open(const char *ns, int mode, int *out)
{
    assert(!strcmp(ns, "wifi"));
    *out = mode;
    return ESP_OK;
}
static esp_err_t nvs_get_str(int handle, const char *key, char *value, size_t *size)
{
    const bool tz = !strcmp(key, "timezone");
    assert(handle == NVS_READONLY && (tz ? *size == sizeof(tz_saved) : !strcmp(key, "ntp_server") && *size == sizeof(saved)));
    if (!(tz ? tz_saved : saved)[0]) return ESP_ERR_NVS_NOT_FOUND;
    strcpy(value, tz ? tz_saved : saved);
    return ESP_OK;
}
static esp_err_t nvs_set_str(int handle, const char *key, const char *value)
{
    assert(handle == NVS_READWRITE);
    strcpy(!strcmp(key, "timezone") ? tz_pending : pending, value);
    return ESP_OK;
}
static esp_err_t nvs_commit(int handle)
{
    assert(handle == NVS_READWRITE);
    if (fail_commit) return ESP_FAIL;
    strcpy(saved, pending);
    strcpy(tz_saved, tz_pending);
    return ESP_OK;
}
static void nvs_close(int handle) { (void)handle; }
static void queue_wifi_work(unsigned bits) { assert(bits == WIFI_WORK_NTP_CONFIG); ++scheduled; }
typedef struct { const char *server; bool wait_for_sync; } esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(name) { (name), true }
static esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *cfg)
{
    assert(!cfg->wait_for_sync && !sdk_server);
    ++inits;
    if (fail_init) return ESP_FAIL;
    sdk_server = cfg->server;
    return ESP_OK;
}
static void sntp_setservername(int idx, const char *name)
{
    assert(idx == 0 && in_tcpip && name == sdk_server);
}
static esp_err_t esp_netif_tcpip_exec(esp_err_t (*fn)(void *), void *arg)
{
    in_tcpip = true;
    esp_err_t result = fn(arg);
    in_tcpip = false;
    return result;
}
static esp_err_t esp_netif_sntp_start(void) { assert(sdk_server); ++starts; return ESP_OK; }
'''
test = r'''
int main(void)
{
    char server[NTP_SERVER_SIZE];
    assert(wifi_ntp_read(server) == ESP_OK && !strcmp(server, "pool.ntp.org"));
    wifi_ntp_update(true);
    assert(!inits && !starts);
    const char *invalid[] = {"", ".", "ntp..lan", "-ntp.lan", "ntp-.lan",
                             "https://ntp.lan", "10.0.0.1:123", "256.0.1.9", "10.0.0", "ntp lan"};
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i)
        assert(wifi_ntp_save(invalid[i]) == ESP_ERR_INVALID_ARG);
    assert(!scheduled);
    s_status = WIFI_STATUS_UP;
    fail_init = true;
    wifi_ntp_update(true);
    assert(inits == 1 && !sdk_server);
    fail_init = false;
    wifi_ntp_update(true);
    assert(inits == 2 && !strcmp(sdk_server, "pool.ntp.org"));
    assert(wifi_ntp_save("10.12.0.53") == ESP_OK && scheduled == 1);
    assert(wifi_ntp_read(server) == ESP_OK && !strcmp(server, "10.12.0.53"));
    wifi_ntp_update(false);
    assert(inits == 2 && starts == 1 && !strcmp(sdk_server, "10.12.0.53"));
    wifi_ntp_update(false);
    assert(starts == 1);
    wifi_ntp_update(true);
    assert(starts == 2 && !strcmp(sdk_server, "10.12.0.53"));
    fail_commit = true;
    assert(wifi_ntp_save("replacement.lan") == ESP_FAIL && scheduled == 1);
    assert(wifi_ntp_read(server) == ESP_OK && !strcmp(server, "10.12.0.53"));
    fail_commit = false;
    s_status = WIFI_STATUS_CONNECTING;
    assert(wifi_ntp_save("ntp-gateway.lan.") == ESP_OK && scheduled == 2);
    wifi_ntp_update(false);
    assert(starts == 2);
    s_status = WIFI_STATUS_UP;
    wifi_ntp_update(true);
    assert(inits == 2 && starts == 3 && !strcmp(sdk_server, "ntp-gateway.lan."));

    // Time zone for access schedules: default UTC, POSIX rule applied on save.
    char tz[TIMEZONE_SIZE];
    strcpy(tz_pending, "");
    assert(wifi_timezone_read(tz) == ESP_OK && !strcmp(tz, "UTC0"));
    const char *bad_tz[] = {"", "CET-1;rm", "Europe/Rome rule", "CET-1CEST,M3.5.0,M10.5.0/3 ",
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"};
    for (size_t i = 0; i < sizeof(bad_tz)/sizeof(*bad_tz); ++i)
        assert(wifi_timezone_save(bad_tz[i]) == ESP_ERR_INVALID_ARG);
    assert(wifi_timezone_save("CET-1CEST,M3.5.0,M10.5.0/3") == ESP_OK);
    assert(wifi_timezone_read(tz) == ESP_OK && !strcmp(tz, "CET-1CEST,M3.5.0,M10.5.0/3"));
    struct tm local;
    const time_t summer = 1782900000; // 2026-07-01 10:00 UTC
    assert(localtime_r(&summer, &local) && local.tm_hour == 12);
    fail_commit = true;
    assert(wifi_timezone_save("UTC0") == ESP_FAIL);
    assert(localtime_r(&summer, &local) && local.tm_hour == 12); // not applied without commit
    fail_commit = false;
    assert(wifi_timezone_save("<+0530>-5:30") == ESP_OK);
    assert(localtime_r(&summer, &local) && local.tm_hour == 15 && local.tm_min == 30);
}
'''
with tempfile.TemporaryDirectory() as temp:
    source = Path(temp, "ntp.c")
    source.write_text(shim + adapter + test)
    executable = Path(temp, "ntp")
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-I", str(root / "components/wifi_manager/include"),
                    "-I", str(root / "tests/host/web_shim"),
                    str(source), "-o", str(executable)], check=True)
    subprocess.run([executable], check=True)
