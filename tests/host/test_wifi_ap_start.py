#!/usr/bin/env python3
"""Inject startup failures into the native recovery AP and DNS lifecycle."""
from pathlib import Path
import subprocess
import tempfile

from test_gpio_lifecycle import extract_function

root = Path(__file__).resolve().parents[2]
wifi = root / "components/wifi_manager"
source = (wifi / "wifi_manager.c").read_text()
adapter = "\n".join(extract_function(source, signature) for signature in (
    "static int dns_open_socket(", "static void dns_server_task(",
    "static void dns_stop_locked(", "static void wifi_disable_ap_mode(",
    "esp_err_t wifi_start_ap(", "static void wifi_stop_ap_locked(void)\n",
    "void wifi_stop_ap(", "bool wifi_ap_is_active("))

shim = r'''
#include <arpa/inet.h>
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include "wifi_manager.h"

#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY 99
enum {WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA};
enum {WIFI_IF_AP, WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_PSK};
enum stage {NONE, MODE, CONFIG, SOCKET, TIMEOUT, BIND, TASK};

typedef void *TaskHandle_t;
typedef struct {struct {
    uint8_t ssid[32], password[64], ssid_len, channel, max_connection, authmode;
} ap;} wifi_config_t;

static enum stage failure;
static bool cleanup_fails, s_setup_only, s_ap_active, socket_open, bound, timeout_set;
static bool locked, child_ready, stop_signal;
static unsigned stops, notifications, active_notifications, tasks_started;
static int mode = WIFI_MODE_STA;
enum {s_ap_lock, s_dns_stopped};
static void (*child)(void *);
static void *child_arg;
static wifi_ap_settings_t s_ap_cfg = {.ssid="SKAC-fixture", .password="test-only"};
static wifi_config_t applied;
static void clear_ap_handoff(void) { assert(locked); }
static void notify_ap_status(void)
{
    assert(!locked);
    if(s_ap_active) {
        assert(socket_open && bound && child && child_ready);
        ++active_notifications;
    }
    ++notifications;
}
#define ESP_LOGW(tag, msg, ...) ((void)0)
#define ESP_LOGI(tag, msg, ...) ((void)0)
static size_t strlcpy(char *out, const char *in, size_t size)
{ snprintf(out, size, "%s", in); return strlen(in); }

static void xSemaphoreTake(int semaphore, int timeout)
{
    assert(timeout == portMAX_DELAY);
    if(semaphore == s_ap_lock) { assert(!locked); locked = true; return; }
    assert(semaphore == s_dns_stopped && locked && child && !s_ap_active);
    child(child_arg);
    assert(stop_signal && !child && !socket_open);
    stop_signal = false;
}
static void xSemaphoreGive(int semaphore)
{
    assert(locked);
    if(semaphore == s_ap_lock) { locked = false; return; }
    assert(semaphore == s_dns_stopped && !socket_open);
    stop_signal = true;
}
static int xTaskCreate(void (*entry)(void *), const char *name, unsigned stack,
                       void *arg, int priority, TaskHandle_t *out)
{
    assert(locked && !s_ap_active && !child && socket_open && bound && timeout_set);
    assert(!strcmp(name, "dns_srv") && stack==4096 && priority==5 && (intptr_t)arg==7);
    if(failure == TASK)return 0;
    child = entry;
    child_arg = arg;
    *out = &child;
    ++tasks_started;
    return pdPASS;
}
static void xTaskNotifyGive(TaskHandle_t task)
{ assert(task == &child && !child_ready && s_ap_active); child_ready = true; }
static void ulTaskNotifyTake(int clear, int timeout)
{ assert(clear == pdTRUE && timeout == portMAX_DELAY && child_ready); child_ready = false; }
static void vTaskDelete(void *task)
{ assert(!task && stop_signal); child = NULL; ++stops; }

static esp_err_t esp_wifi_set_mode(int requested)
{
    assert(locked && !s_ap_active);
    const bool starting = requested == WIFI_MODE_AP || requested == WIFI_MODE_APSTA;
    if(starting ? failure == MODE : cleanup_fails) return ESP_FAIL;
    mode = requested;
    return ESP_OK;
}
static esp_err_t esp_wifi_set_config(int iface, const wifi_config_t *config)
{
    assert(locked && !s_ap_active && iface==WIFI_IF_AP);
    assert(mode==(s_setup_only ? WIFI_MODE_AP : WIFI_MODE_APSTA));
    assert(config->ap.channel == 1 && config->ap.max_connection == 4);
    if(failure == CONFIG)return ESP_FAIL;
    applied = *config;
    return ESP_OK;
}

static int fake_socket(int domain, int type, int protocol)
{
    assert(locked && !s_ap_active && !socket_open);
    assert(domain == AF_INET && type == SOCK_DGRAM && protocol == IPPROTO_UDP);
    if(failure == SOCKET)return -1;
    socket_open = true;
    return 7;
}
static int fake_setsockopt(int sock, int level, int name, const void *value, socklen_t size)
{
    assert(sock==7 && socket_open && level==SOL_SOCKET);
    if(name == SO_REUSEADDR)return 0;
    assert(name==SO_RCVTIMEO && size==sizeof(struct timeval));
    assert(((const struct timeval *)value)->tv_usec==100000);
    if(failure == TIMEOUT)return -1;
    timeout_set = true;
    return 0;
}
static int fake_bind(int sock, const struct sockaddr *address, socklen_t size)
{
    assert(sock==7 && socket_open && timeout_set && !s_ap_active);
    assert(size==sizeof(struct sockaddr_in) && ntohs(((const struct sockaddr_in *)address)->sin_port)==53);
    if(failure == BIND)return -1;
    bound = true;
    return 0;
}
static int fake_close(int sock)
{
    assert(sock==7 && socket_open && !s_ap_active);
    socket_open = bound = timeout_set = false;
    return 0;
}
#define socket fake_socket
#define setsockopt fake_setsockopt
#define bind fake_bind
#define close fake_close
'''

checks = r'''
static void expect_running(void)
{
    assert(wifi_ap_is_active() && socket_open && bound && child && child_ready);
    assert(applied.ap.ssid_len==strlen(s_ap_cfg.ssid));
    assert(!memcmp(applied.ap.ssid, s_ap_cfg.ssid, applied.ap.ssid_len));
    assert(applied.ap.authmode==(s_ap_cfg.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN));
    assert(!strcmp((const char *)applied.ap.password, s_ap_cfg.password));
}
static void expect_stopped(int expected_mode)
{
    assert(!wifi_ap_is_active() && !socket_open && !child && !stop_signal && !locked);
    assert(mode == expected_mode);
}
int main(void)
{
    for(enum stage step=MODE;step<=TASK;step++) {
        const unsigned notices = notifications, before = tasks_started;
        failure = step;
        assert(wifi_start_ap()!=ESP_OK);
        expect_stopped(WIFI_MODE_STA);
        assert(notifications==notices && tasks_started==before);

        failure = NONE;
        assert(wifi_start_ap()==ESP_OK);
        expect_running();
        assert(active_notifications && notifications==notices+1 && tasks_started==before+1);

        // A failed restart must also close the previous socket and DNS task.
        const unsigned stopped_before = stops;
        failure = step;
        assert(wifi_start_ap()!=ESP_OK);
        expect_stopped(WIFI_MODE_STA);
        assert(stops==stopped_before+1 && notifications==notices+2);

        failure = NONE;
        assert(wifi_start_ap()==ESP_OK);
        expect_running();
        assert(wifi_start_ap()==ESP_OK);
        expect_running();
        wifi_stop_ap();
        expect_stopped(WIFI_MODE_STA);
    }
    s_setup_only = true;
    s_ap_cfg.password[0] = 0;
    failure = BIND;
    assert(wifi_start_ap()!=ESP_OK);
    expect_stopped(WIFI_MODE_NULL);
    cleanup_fails = true;
    assert(wifi_start_ap()!=ESP_OK);
    expect_stopped(WIFI_MODE_AP);
    cleanup_fails = false;
    failure = NONE;
    assert(wifi_start_ap()==ESP_OK);
    expect_running();
    wifi_stop_ap();
    expect_stopped(WIFI_MODE_NULL);
    assert(tasks_started==stops);
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="skac-wifi-ap-start-") as directory:
    path = Path(directory) / "ap_start.c"
    executable = path.with_suffix("")
    path.write_text(shim + adapter + checks)
    subprocess.run(
        ["cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
         "-I" + str(wifi / "include"), "-I" + str(root / "tests/host/web_shim"),
         str(path), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
