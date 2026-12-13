// SPDX-License-Identifier: GPL-3.0-only
// Adapted from robertoamd90/blu-button-bridge at
// bf5822b2f4822e2722da7d9a2818482e5dfdd87b. See THIRD_PARTY_NOTICES.md.
#include <ctype.h>
#include <string.h>
#include <stdbool.h>
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "nvs.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "wifi_manager.h"
#include "esp_log.h"

#include <stdlib.h>
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "lwip/sockets.h"
#include "lwip/apps/sntp.h"

static const char *TAG = "wifi";
static bool s_setup_only;
static const TickType_t AP_HANDOFF_TIMEOUT_TICKS = pdMS_TO_TICKS(15000);
static const uint32_t WIFI_WORK_RECONNECT        = (1U << 0);
static const uint32_t WIFI_WORK_AP_HANDOFF_CLOSE = (1U << 1);
static const uint32_t WIFI_WORK_NTP_NETWORK      = (1U << 2);
static const uint32_t WIFI_WORK_NTP_CONFIG       = (1U << 3);
static const uint32_t WIFI_WORK_SCAN             = (1U << 4);
static portMUX_TYPE s_scan_lock = portMUX_INITIALIZER_UNLOCKED;
static wifi_scan_done_fn s_scan_done;
static void *s_scan_context;

#define NTP_DEFAULT_SERVER "pool.ntp.org"
#define NTP_SERVER_SIZE 254

static uint32_t s_station_session; // event loop owns writes; odd values denote a connected station
static volatile wifi_status_t s_status = WIFI_STATUS_NOT_CONFIG;
static wifi_status_cb_t     s_status_cb = NULL;
static wifi_ap_status_cb_t  s_ap_status_cb = NULL;
static TimerHandle_t        s_reconnect_timer = NULL;
static TimerHandle_t        s_ap_handoff_timer = NULL;
static _Atomic bool         s_ap_active = false;
static volatile bool        s_ap_handoff_armed = false;
static volatile bool        s_error_latched = false;
static volatile bool        s_manual_reconfig_in_progress = false;
static TaskHandle_t         s_worker_task_handle = NULL;
static StaticSemaphore_t    s_ap_lock_storage, s_dns_stopped_storage;
static SemaphoreHandle_t    s_ap_lock, s_dns_stopped;
static esp_netif_t         *s_sta_netif = NULL;

static void set_status(wifi_status_t status);
static void notify_ap_status(void);
static void clear_ap_handoff(void);
static void wifi_stop_ap_locked(void);
static bool ap_handoff_available(void);
static void queue_wifi_work(uint32_t work_bits);
static void wifi_worker_task(void *arg);
static void wifi_ntp_update(bool reconnect);
static void ap_handoff_timer_cb(TimerHandle_t t);
static bool wifi_reason_is_config_error(wifi_err_reason_t reason);
static bool load_credentials(char *ssid, size_t ssid_len, char *pass, size_t pass_len);
static esp_err_t wifi_credentials_read(char *ssid, size_t ssid_len, char *pass, size_t pass_len);
static esp_err_t wifi_credentials_write(const char *ssid, const char *pass);
static void wifi_ap_load_defaults(wifi_ap_settings_t *cfg);
static esp_err_t wifi_ap_read_config(wifi_ap_settings_t *cfg);
static esp_err_t wifi_ap_store_config(const wifi_ap_settings_t *cfg);
static esp_err_t wifi_ap_apply_config(const wifi_ap_settings_t *cfg);
static bool wifi_apply_sta_config_and_connect(const char *ssid, const char *pass);
static bool wifi_reload_credentials_and_connect(void);
static void wifi_connect(const char *ssid, const char *pass);

// AP config in RAM — ssid is overwritten at runtime by wifi_ap_load_config (MAC-based)
static wifi_ap_settings_t s_ap_cfg = {
    .enabled  = false,
    .ssid     = "SKAC-000000",
    .password = "12345678",
};

// ── Event handlers ─────────────────────────────────────────────────────────────

static void set_status(wifi_status_t status)
{
    if (s_status == status) return;
    switch (status) {
        case WIFI_STATUS_UP:
        case WIFI_STATUS_NOT_CONFIG:
        case WIFI_STATUS_DISABLED:
            s_error_latched = false;
            break;
        case WIFI_STATUS_ERROR:
            s_error_latched = true;
            break;
        default:
            break;
    }
    s_status = status;
    if (s_status_cb) {
        s_status_cb(status);
    }
}

static void notify_ap_status(void)
{
    if (s_ap_status_cb) {
        s_ap_status_cb(s_ap_active);
    }
}

static void clear_ap_handoff(void)
{
    s_ap_handoff_armed = false;
    if (s_ap_handoff_timer) {
        xTimerStop(s_ap_handoff_timer, 0);
    }
}

static bool ap_handoff_available(void)
{
    return s_ap_active && !s_ap_cfg.enabled;
}

static void queue_wifi_work(uint32_t work_bits)
{
    if (!s_worker_task_handle) {
        return;
    }

    xTaskNotify(s_worker_task_handle, work_bits, eSetBits);
}

bool wifi_scan_pending(void)
{
    portENTER_CRITICAL(&s_scan_lock);
    bool pending = s_scan_done != NULL;
    portEXIT_CRITICAL(&s_scan_lock);
    return pending;
}

esp_err_t wifi_scan_request(wifi_scan_done_fn done, void *context)
{
    if (!done) return ESP_ERR_INVALID_ARG;
    if (!s_worker_task_handle) return ESP_FAIL;

    portENTER_CRITICAL(&s_scan_lock);
    if (s_scan_done) {
        portEXIT_CRITICAL(&s_scan_lock);
        return ESP_ERR_INVALID_STATE;
    }
    s_scan_done = done;
    s_scan_context = context;
    portEXIT_CRITICAL(&s_scan_lock);
    queue_wifi_work(WIFI_WORK_SCAN);
    return ESP_OK;
}

static void run_wifi_scan(void)
{
    portENTER_CRITICAL(&s_scan_lock);
    wifi_scan_done_fn done = s_scan_done;
    void *context = s_scan_context;
    portEXIT_CRITICAL(&s_scan_lock);

    cJSON *networks = NULL;
    esp_err_t error = wifi_scan_export(&networks);
    done(context, error, networks);

    portENTER_CRITICAL(&s_scan_lock);
    s_scan_done = NULL;
    s_scan_context = NULL;
    portEXIT_CRITICAL(&s_scan_lock);
}

static void wifi_worker_task(void *arg)
{
    (void)arg;

    while (true) {
        uint32_t work_bits = 0;
        xTaskNotifyWait(0, 0xFFFFFFFFu, &work_bits, portMAX_DELAY);

        if (work_bits & WIFI_WORK_RECONNECT) {
            if (!s_manual_reconfig_in_progress &&
                    (s_status == WIFI_STATUS_CONNECTING || s_status == WIFI_STATUS_ERROR)) {
                // ADR-044: losing the station never opens the setup AP. It
                // opens only on first setup, by AP setting or a deliberate
                // recovery-button hold.
                set_status(WIFI_STATUS_CONNECTING);
                esp_wifi_connect();
            }
        }

        if (work_bits & (WIFI_WORK_NTP_NETWORK | WIFI_WORK_NTP_CONFIG))
            wifi_ntp_update((work_bits & WIFI_WORK_NTP_NETWORK) != 0);

        if (work_bits & WIFI_WORK_SCAN)
            run_wifi_scan();

        if (work_bits & WIFI_WORK_AP_HANDOFF_CLOSE) {
            if (!s_ap_handoff_armed) {
                continue;
            }

            s_ap_handoff_armed = false;
            if (s_ap_active && !s_ap_cfg.enabled && s_status == WIFI_STATUS_UP) {
                ESP_LOGI(TAG, "closing AP after WiFi handoff timeout");
                wifi_stop_ap();
            }
        }
    }
}

static void on_wifi_got_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
    if (!wifi_station_session()) __atomic_add_fetch(&s_station_session, 1, __ATOMIC_RELEASE);
    set_status(WIFI_STATUS_UP);
    queue_wifi_work(WIFI_WORK_NTP_NETWORK);
    xTimerStop(s_reconnect_timer, 0);
    ESP_LOGI(TAG, "IP: " IPSTR, IP2STR(&event->ip_info.ip));
    bool stopped_ap = false;
    // A station connection can finish while the AP is starting. Apply the
    // normal handoff policy once the AP startup has completed.
    xSemaphoreTake(s_ap_lock, portMAX_DELAY);
    if (s_ap_active && !s_ap_cfg.enabled) {
        if (s_ap_handoff_armed) {
            if (s_ap_handoff_timer && xTimerChangePeriod(s_ap_handoff_timer, AP_HANDOFF_TIMEOUT_TICKS, 0) == pdPASS) {
                ESP_LOGI(TAG, "keeping AP up briefly for WiFi handoff page");
            } else {
                ESP_LOGW(TAG, "failed to start AP handoff timer, stopping AP immediately");
                stopped_ap = true;
            }
        } else {
            stopped_ap = true;
        }
    }
    if (stopped_ap) wifi_stop_ap_locked();
    xSemaphoreGive(s_ap_lock);
    if (stopped_ap) notify_ap_status();
}

static void ap_handoff_timer_cb(TimerHandle_t t)
{
    (void)t;
    queue_wifi_work(WIFI_WORK_AP_HANDOFF_CLOSE);
}

static void reconnect_timer_cb(TimerHandle_t t)
{
    (void)t;
    queue_wifi_work(WIFI_WORK_RECONNECT);
}

static void on_wifi_disconnected(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;
    if (wifi_station_session()) __atomic_add_fetch(&s_station_session, 1, __ATOMIC_RELEASE);
    wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)data;

    if (s_manual_reconfig_in_progress) {
        return;
    }

    ESP_LOGI(TAG, "disconnected from WiFi (reason %d)", event ? event->reason : 0);
    clear_ap_handoff();

    if (s_status != WIFI_STATUS_DISABLED && s_status != WIFI_STATUS_NOT_CONFIG) {
        if (!event || (event->reason != WIFI_REASON_ASSOC_LEAVE &&
                       event->reason != WIFI_REASON_STA_LEAVING)) {
            if (event && wifi_reason_is_config_error(event->reason)) {
                set_status(WIFI_STATUS_ERROR);
            } else {
                set_status(WIFI_STATUS_CONNECTING);
            }
            xTimerReset(s_reconnect_timer, 0);
        }
    }
}

// ── Private helpers ────────────────────────────────────────────────────────────

static bool load_credentials(char *ssid, size_t ssid_len,
                              char *pass, size_t pass_len)
{
    return wifi_credentials_read(ssid, ssid_len, pass, pass_len) == ESP_OK &&
           ssid && ssid[0] != '\0';
}

static esp_err_t wifi_credentials_read(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    if (!ssid || ssid_len == 0 || !pass || pass_len == 0) return ESP_ERR_INVALID_ARG;

    ssid[0] = '\0';
    pass[0] = '\0';

    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    size_t ssid_len_local = ssid_len;
    err = nvs_get_str(nvs, "ssid", ssid, &ssid_len_local);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    } else if (err != ESP_OK) {
        nvs_close(nvs);
        return err;
    }

    size_t pass_len_local = pass_len;
    esp_err_t pass_err = nvs_get_str(nvs, "pass", pass, &pass_len_local);
    if (pass_err == ESP_ERR_NVS_NOT_FOUND) pass_err = ESP_OK;

    nvs_close(nvs);
    return (err != ESP_OK) ? err : pass_err;
}

static esp_err_t wifi_credentials_write(const char *ssid, const char *pass)
{
    if (!ssid || !pass) return ESP_ERR_INVALID_ARG;

    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;

    err = nvs_set_str(nvs, "ssid", ssid);
    if (err == ESP_OK) err = nvs_set_str(nvs, "pass", pass);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}

static bool ntp_server_valid(const char *server)
{
    if (!server) return false;
    size_t len = strlen(server);
    if (!len || len >= NTP_SERVER_SIZE) return false;

    // Numeric dotted input must be a complete IPv4 address.
    if (strchr(server, '.') && strspn(server, "0123456789.") == len) {
        struct in_addr address;
        return inet_pton(AF_INET, server, &address) == 1;
    }

    if (server[len - 1] == '.') --len; // Optional DNS root suffix.
    size_t label = 0;
    for (size_t i = 0; i < len; ++i) {
        const char c = server[i];
        if (c == '.') {
            if (!label || server[i - 1] == '-') return false;
            label = 0;
        } else {
            const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                               (c >= '0' && c <= '9');
            if ((!alnum && (c != '-' || label == 0)) || ++label > 63) return false;
        }
    }
    return label && server[len - 1] != '-';
}

static esp_err_t wifi_ntp_read(char server[NTP_SERVER_SIZE])
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READONLY, &nvs);
    if (err == ESP_OK) {
        size_t size = NTP_SERVER_SIZE;
        err = nvs_get_str(nvs, "ntp_server", server, &size);
        nvs_close(nvs);
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        memcpy(server, NTP_DEFAULT_SERVER, sizeof(NTP_DEFAULT_SERVER));
        return ESP_OK;
    }
    if (err == ESP_OK && !ntp_server_valid(server)) return ESP_ERR_INVALID_STATE;
    return err;
}

esp_err_t wifi_ntp_save(const char *server)
{
    if (!ntp_server_valid(server)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = nvs_set_str(nvs, "ntp_server", server);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err == ESP_OK) queue_wifi_work(WIFI_WORK_NTP_CONFIG);
    return err;
}

// Local time zone for access schedules (Phase B): a POSIX TZ rule, so DST
// needs no database. Stored beside the NTP server; default UTC. The access
// manager applies it (TZ is read by the evaluator under its mutex).
#define TIMEZONE_SIZE WIFI_TIMEZONE_SIZE
#define TIMEZONE_DEFAULT "UTC0"
// Bounded decimal at *p; false if absent or above max.
static bool tz_number(const char **p, unsigned max, unsigned *out)
{
    unsigned v = 0, digits = 0;
    while (**p >= '0' && **p <= '9' && digits < 3) v = v * 10u + (unsigned)(*(*p)++ - '0'), ++digits;
    if (out) *out = v;
    return digits && v <= max;
}
// Zone abbreviation: three or more letters, or <...> of letters, digits and signs.
static bool tz_name(const char **p)
{
    const char *s = *p;
    if (*s == '<') {
        const char *end = ++s;
        while (isalnum((unsigned char)*end) || *end == '+' || *end == '-') ++end;
        if (*end != '>' || end - s < 3) return false;
        *p = end + 1;
        return true;
    }
    while (isalpha((unsigned char)*s)) ++s;
    if (s - *p < 3) return false;
    *p = s;
    return true;
}
// [+-]hh[:mm[:ss]]; hh up to max (24 for offsets, 167 for rule times).
static bool tz_time(const char **p, unsigned max)
{
    if (**p == '+' || **p == '-') ++*p;
    if (!tz_number(p, max, NULL)) return false;
    for (int i = 0; i < 2 && **p == ':'; i++) {
        ++*p;
        if (!(**p >= '0' && **p <= '5' && (*p)[1] >= '0' && (*p)[1] <= '9')) return false;
        *p += 2;
    }
    return true;
}
// Jn (1-365), n (0-365) or Mm.w.d, then an optional /time.
static bool tz_date(const char **p)
{
    if (**p == 'M') {
        unsigned m, w, d;
        ++*p;
        if (!tz_number(p, 12, &m) || !m || *(*p)++ != '.' || !tz_number(p, 5, &w) || !w ||
            *(*p)++ != '.' || !tz_number(p, 6, &d))
            return false;
    } else {
        unsigned n;
        const bool julian = **p == 'J';
        if (julian) ++*p;
        if (!tz_number(p, 365, &n) || (julian && !n)) return false;
    }
    if (**p == '/') {
        ++*p;
        return tz_time(p, 167);
    }
    return true;
}
// POSIX TZ: std offset [dst [offset] [,date[/time],date[/time]]]. Anything
// else is refused rather than silently read as UTC by the C library.
static bool timezone_valid(const char *tz)
{
    const size_t len = tz ? strlen(tz) : 0;
    if (!len || len >= TIMEZONE_SIZE) return false;
    const char *p = tz;
    if (!tz_name(&p) || !tz_time(&p, 24)) return false;
    if (!*p) return true;
    if (!tz_name(&p)) return false;
    if (*p != ',' && !tz_time(&p, 24)) return false;
    // Daylight time needs its own rule: without one the C library picks the dates.
    if (*p++ != ',' || !tz_date(&p) || *p++ != ',' || !tz_date(&p)) return false;
    return !*p;
}
bool wifi_timezone_valid(const char *tz) { return timezone_valid(tz); }
static bool timezone_name_valid(const char *name)
{
    const size_t len = name ? strlen(name) : 0;
    return len < WIFI_TIMEZONE_NAME_SIZE &&
           strspn(name ? name : "", "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_+-/") == len;
}
esp_err_t wifi_timezone_read(char tz[WIFI_TIMEZONE_SIZE], char *name)
{
    nvs_handle_t nvs;
    if (name) name[0] = 0;
    esp_err_t err = nvs_open("wifi", NVS_READONLY, &nvs);
    if (err == ESP_OK) {
        size_t size = TIMEZONE_SIZE;
        err = nvs_get_str(nvs, "timezone", tz, &size);
        size = WIFI_TIMEZONE_NAME_SIZE;
        if (err == ESP_OK && name) {
            const esp_err_t named = nvs_get_str(nvs, "tz_name", name, &size);
            if (named == ESP_ERR_NVS_NOT_FOUND) name[0] = 0;
            else if (named != ESP_OK) err = named;
            else if (!timezone_name_valid(name)) err = ESP_ERR_INVALID_STATE;
        }
        nvs_close(nvs);
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        memcpy(tz, TIMEZONE_DEFAULT, sizeof(TIMEZONE_DEFAULT));
        return ESP_OK;
    }
    if (err == ESP_OK && !timezone_valid(tz)) return ESP_ERR_INVALID_STATE;
    return err;
}
esp_err_t wifi_timezone_save(const char *tz, const char *name)
{
    if (!timezone_valid(tz) || !timezone_name_valid(name)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = nvs_set_str(nvs, "timezone", tz);
    if (err == ESP_OK) err = nvs_set_str(nvs, "tz_name", name ? name : "");
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}

static uint32_t s_ntp_synced_s;
static void ntp_synced(struct timeval *tv)
{
    (void)tv;
    __atomic_store_n(&s_ntp_synced_s, (uint32_t)(esp_timer_get_time() / 1000000) + 1u, __ATOMIC_RELAXED);
}
int32_t wifi_ntp_synced_ago_s(void)
{
    const uint32_t synced = __atomic_load_n(&s_ntp_synced_s, __ATOMIC_RELAXED);
    return synced ? (int32_t)((uint32_t)(esp_timer_get_time() / 1000000) + 1u - synced) : -1;
}

static char s_ntp_active[NTP_SERVER_SIZE];

static esp_err_t ntp_set_server_on_tcpip(void *server)
{
    // lwIP borrows the name pointer and reads it on its TCP/IP thread.
    strcpy(s_ntp_active, server);
    sntp_setservername(0, s_ntp_active);
    return ESP_OK;
}

static void wifi_ntp_update(bool reconnect)
{
    // Only the existing Wi-Fi worker owns the service lifecycle.
    static bool initialized;
    if (s_status != WIFI_STATUS_UP) return;

    char server[NTP_SERVER_SIZE];
    esp_err_t err = wifi_ntp_read(server);
    if (err == ESP_OK && !initialized) {
        strcpy(s_ntp_active, server);
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(s_ntp_active);
        config.wait_for_sync = false;
        config.sync_cb = ntp_synced;
        err = esp_netif_sntp_init(&config);
        initialized = err == ESP_OK;
    } else if (err == ESP_OK) {
        const bool changed = strcmp(s_ntp_active, server) != 0;
        if (changed) err = esp_netif_tcpip_exec(ntp_set_server_on_tcpip, server);
        if (err == ESP_OK && (changed || reconnect)) err = esp_netif_sntp_start();
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "Could not configure NTP: %s", esp_err_to_name(err));
}

static bool wifi_reason_is_config_error(wifi_err_reason_t reason)
{
    switch (reason) {
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_ASSOC_FAIL:
        case WIFI_REASON_IE_INVALID:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_IE_IN_4WAY_DIFFERS:
        case WIFI_REASON_GROUP_CIPHER_INVALID:
        case WIFI_REASON_PAIRWISE_CIPHER_INVALID:
        case WIFI_REASON_AKMP_INVALID:
        case WIFI_REASON_UNSUPP_RSN_IE_VERSION:
        case WIFI_REASON_INVALID_RSN_IE_CAP:
        case WIFI_REASON_802_1X_AUTH_FAILED:
        case WIFI_REASON_CIPHER_SUITE_REJECTED:
        case WIFI_REASON_BAD_CIPHER_OR_AKM:
        case WIFI_REASON_NOT_AUTHORIZED_THIS_LOCATION:
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        case WIFI_REASON_ASSOC_NOT_AUTHED:
        case WIFI_REASON_CONNECTION_FAIL:
            return true;
        default:
            return false;
    }
}

static bool wifi_apply_sta_config_and_connect(const char *ssid, const char *pass)
{
    if (!ssid || ssid[0] == '\0') {
        return false;
    }

    wifi_config_t cfg = {};
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;

    size_t ssid_len = strnlen(ssid, sizeof(cfg.sta.ssid));
    memcpy(cfg.sta.ssid, ssid, ssid_len);
    strlcpy((char *)cfg.sta.password, pass ? pass : "", sizeof(cfg.sta.password));

    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "set sta config failed: %s", esp_err_to_name(err));
        return false;
    }

    err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "connect attempt failed: %s", esp_err_to_name(err));
        return false;
    }

    return true;
}

static bool wifi_reload_credentials_and_connect(void)
{
    char ssid[33] = {};
    char pass[65] = {};

    if (!load_credentials(ssid, sizeof(ssid), pass, sizeof(pass))) {
        set_status(WIFI_STATUS_NOT_CONFIG);
        return false;
    }

    ESP_LOGI(TAG, "connecting to %s", ssid);
    set_status(WIFI_STATUS_CONNECTING);
    bool started = wifi_apply_sta_config_and_connect(ssid, pass);
    if (!started) {
        set_status(WIFI_STATUS_ERROR);
    }
    return started;
}

static char s_hostname[32];
static char s_web_host[WIFI_WEB_HOST_SIZE];

const char *wifi_device_hostname(void) { return s_hostname; }
const char *wifi_web_host(void) { return s_web_host; }

esp_err_t wifi_web_host_save(const char *name)
{
    if (!name || strlen(name) >= WIFI_WEB_HOST_SIZE || (name[0] && !ntp_server_valid(name)))
        return ESP_ERR_INVALID_ARG;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = name[0] ? nvs_set_str(nvs, "web_host", name) : nvs_erase_key(nvs, "web_host");
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err == ESP_OK) strlcpy(s_web_host, name, sizeof(s_web_host));
    return err;
}

static void load_web_host(void)
{
    nvs_handle_t nvs;
    size_t size = sizeof(s_web_host);
    if (nvs_open("wifi", NVS_READONLY, &nvs) != ESP_OK) return;
    if (nvs_get_str(nvs, "web_host", s_web_host, &size) != ESP_OK || !ntp_server_valid(s_web_host))
        s_web_host[0] = '\0';
    nvs_close(nvs);
}

static void set_device_hostname(void)
{
    if (!s_sta_netif) return;

    uint8_t mac[6];
    char *hostname = s_hostname;
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
        // If we can't read the MAC address, use a generic hostname. This is unlikely to happen, but better than failing completely.
        strlcpy(hostname, "blubuttonbridge", sizeof(s_hostname));
    } else {
        snprintf(hostname, sizeof(s_hostname), "skac-%02x%02x%02x",
                 mac[3], mac[4], mac[5]);
    }

    esp_err_t err = esp_netif_set_hostname(s_sta_netif, hostname);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "hostname set to %s", hostname);
    } else {
        ESP_LOGW(TAG, "failed to set hostname: %s", esp_err_to_name(err));
    }
}

// Starts a connection attempt and lets retries continue in the background.
static void wifi_connect(const char *ssid, const char *pass)
{
    xTimerStop(s_reconnect_timer, 0);
    s_error_latched = false;
    set_status(WIFI_STATUS_CONNECTING);
    s_manual_reconfig_in_progress = true;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(200));

    bool started = wifi_apply_sta_config_and_connect(ssid, pass);
    s_manual_reconfig_in_progress = false;

    if (!started) {
        set_status(WIFI_STATUS_ERROR);
        xTimerReset(s_reconnect_timer, 0);
    }
}

// ── Public API ────────────────────────────────────────────────────────────────

esp_err_t wifi_connect_api(const char *ssid, const char *pass, bool password_provided)
{
    if (s_setup_only) return ESP_ERR_INVALID_STATE;
    char pass_to_use[65] = {};
    if (!password_provided) {
        char saved_ssid[33] = {};
        char saved_pass[65] = {};
        if (load_credentials(saved_ssid, sizeof(saved_ssid), saved_pass, sizeof(saved_pass)) &&
                strcmp(saved_ssid, ssid) == 0 &&
                strlen(saved_pass) > 0) {
            strlcpy(pass_to_use, saved_pass, sizeof(pass_to_use));
        }
    } else {
        strlcpy(pass_to_use, pass, sizeof(pass_to_use));
    }

    const esp_err_t saved = wifi_credentials_write(ssid, pass_to_use);
    if (saved == ESP_OK) wifi_connect(ssid, pass_to_use);
    memset(pass_to_use, 0, sizeof(pass_to_use));
    return saved;
}

const char *wifi_status_str(wifi_status_t s)
{
    static const char *names[] = {
#define X(name, str) str,
        WIFI_STATUS_LIST
#undef X
    };
    return (s < sizeof(names)/sizeof(*names)) ? names[s] : "?";
}

wifi_status_t wifi_get_status(void)
{
    return s_status;
}

uint32_t wifi_station_session(void)
{
    uint32_t session = __atomic_load_n(&s_station_session, __ATOMIC_ACQUIRE);
    return (session & 1u) ? session : 0;
}

bool wifi_get_sta_ip(char *buf, size_t len)
{
    if (!buf || len == 0 || !s_sta_netif) {
        return false;
    }

    buf[0] = '\0';

    esp_netif_ip_info_t ip_info = {0};
    if (esp_netif_get_ip_info(s_sta_netif, &ip_info) != ESP_OK || ip_info.ip.addr == 0) {
        return false;
    }

    snprintf(buf, len, IPSTR, IP2STR(&ip_info.ip));
    return true;
}

bool wifi_get_error_latched(void)
{
    return s_error_latched;
}

bool wifi_should_offer_ap_handoff(void)
{
    return ap_handoff_available();
}

bool wifi_arm_ap_handoff(void)
{
    clear_ap_handoff();

    if (!ap_handoff_available()) {
        return false;
    }

    s_ap_handoff_armed = true;
    return true;
}

void wifi_complete_ap_handoff(void)
{
    if (!s_ap_handoff_armed) {
        return;
    }

    clear_ap_handoff();
    if (s_ap_active && !s_ap_cfg.enabled && s_status == WIFI_STATUS_UP) {
        ESP_LOGI(TAG, "closing AP after WiFi handoff callback");
        wifi_stop_ap();
    }
}

void wifi_set_status_callback(wifi_status_cb_t cb)
{
    s_status_cb = cb;
    if (s_status_cb) {
        s_status_cb(s_status);
    }
}

void wifi_set_ap_status_callback(wifi_ap_status_cb_t cb)
{
    s_ap_status_cb = cb;
    if (s_ap_status_cb) {
        s_ap_status_cb(s_ap_active);
    }
}

void wifi_disconnect(void)
{
    clear_ap_handoff();
    s_manual_reconfig_in_progress = false;
    set_status(WIFI_STATUS_DISABLED);
    xTimerStop(s_reconnect_timer, 0);
    esp_wifi_disconnect();
}

esp_err_t wifi_clean_credentials(void)
{
    nvs_handle_t nvs;
    esp_err_t result=nvs_open("wifi",NVS_READWRITE,&nvs);
    if (result!=ESP_OK) return result;
    result=nvs_erase_key(nvs,"ssid");
    if (result==ESP_ERR_NVS_NOT_FOUND) result=ESP_OK;
    if (result==ESP_OK) {
        result=nvs_erase_key(nvs,"pass");
        if (result==ESP_ERR_NVS_NOT_FOUND) result=ESP_OK;
    }
    if (result==ESP_OK) result=nvs_commit(nvs);
    nvs_close(nvs);
    if (result!=ESP_OK) return result;
    clear_ap_handoff();
    s_manual_reconfig_in_progress=false;
    set_status(WIFI_STATUS_NOT_CONFIG);
    xTimerStop(s_reconnect_timer,0);
    esp_wifi_disconnect();
    return ESP_OK;
}

void wifi_init(bool setup_only)
{
    s_setup_only = setup_only;
    s_ap_lock = xSemaphoreCreateMutexStatic(&s_ap_lock_storage);
    s_dns_stopped = xSemaphoreCreateBinaryStatic(&s_dns_stopped_storage);
    // Stack init
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta_netif = esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(s_sta_netif ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_netif_create_default_wifi_ap() ? ESP_OK : ESP_ERR_NO_MEM);
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    set_device_hostname();
    load_web_host();
    ESP_ERROR_CHECK(esp_wifi_set_mode(s_setup_only ? WIFI_MODE_AP : WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_ERROR_CHECK(xTaskCreate(wifi_worker_task, "wifi_work", 4096, NULL, 5, &s_worker_task_handle) == pdPASS
                    ? ESP_OK
                    : ESP_ERR_NO_MEM);
    s_reconnect_timer = xTimerCreate("wifi_rc", pdMS_TO_TICKS(5000), pdFALSE, NULL, reconnect_timer_cb);
    s_ap_handoff_timer = xTimerCreate("wifi_ap_handoff", AP_HANDOFF_TIMEOUT_TICKS, pdFALSE, NULL, ap_handoff_timer_cb);
    ESP_ERROR_CHECK(s_reconnect_timer && s_ap_handoff_timer ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,   IP_EVENT_STA_GOT_IP,         on_wifi_got_ip,       NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_wifi_disconnected, NULL));

    // Application logic: load config, start AP and/or connect
    wifi_ap_load_config(&s_ap_cfg);

    bool started_from_saved_credentials = !s_setup_only && wifi_reload_credentials_and_connect();
    if (s_ap_cfg.enabled || !started_from_saved_credentials) {
        wifi_start_ap();
    }
}

// ── Captive-portal DNS server ──────────────────────────────────────────────────
// Responds to every UDP DNS query with 192.168.4.1, so the OS pops a
// "sign-in" notification and opens the browser to our config page.

static int dns_open_socket(void)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) return -1;

    int yes = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    // 100 ms receive timeout so the loop reacts quickly to s_ap_active=false
    struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 };
    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_port        = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0 ||
        bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(sock);
        return -1;
    }
    return sock;
}

static void dns_server_task(void *arg)
{
    const int sock = (int)(intptr_t)arg;
    // The starter owns the socket until task creation and publishes AP state
    // before allowing the DNS loop to run.
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    uint8_t buf[512];
    while (s_ap_active) {
        struct sockaddr_in client;
        socklen_t clen = sizeof(client);
        int len = recvfrom(sock, buf, sizeof(buf), 0, (struct sockaddr *)&client, &clen);
        if (len < 12) continue; // timeout or too short

        // Build response: copy query, flip QR bit, set ANCOUNT=1
        if (len + 16 > (int)sizeof(buf)) continue;
        uint8_t resp[512];
        memcpy(resp, buf, len);
        resp[2] = 0x81; // QR=1, AA=1
        resp[3] = 0x80; // RA=1, RCODE=0
        resp[6] = 0; resp[7] = 1; // ANCOUNT=1

        // Validate QNAME labels and make sure QTYPE/QCLASS are present.
        int pos = 12;
        while (pos < len && buf[pos] != 0) {
            uint8_t label_len = buf[pos];
            if (label_len > 63 || pos + 1 + label_len > len) goto malformed_dns_query;
            pos += 1 + label_len;
        }
        if (pos + 5 > len) continue;
        pos += 5;

        // Append A record answer
        int rpos = len;
        resp[rpos++] = 0xC0; resp[rpos++] = 0x0C; // NAME ptr -> offset 12
        resp[rpos++] = 0x00; resp[rpos++] = 0x01;  // TYPE A
        resp[rpos++] = 0x00; resp[rpos++] = 0x01;  // CLASS IN
        resp[rpos++] = 0x00; resp[rpos++] = 0x00;
        resp[rpos++] = 0x00; resp[rpos++] = 60;    // TTL 60s
        resp[rpos++] = 0x00; resp[rpos++] = 0x04;  // RDLENGTH 4
        resp[rpos++] = 192;  resp[rpos++] = 168;
        resp[rpos++] = 4;    resp[rpos++] = 1;     // 192.168.4.1

        sendto(sock, resp, rpos, 0, (struct sockaddr *)&client, clen);
        continue;
malformed_dns_query:
        ;
    }
    close(sock);
    xSemaphoreGive(s_dns_stopped);
    vTaskDelete(NULL);
}

// ── AP lifecycle ───────────────────────────────────────────────────────────────

// Caller holds s_ap_lock. Do not reuse the port until the DNS task closes it.
static void dns_stop_locked(void)
{
    if (!s_ap_active) return;
    s_ap_active = false;
    xSemaphoreTake(s_dns_stopped, portMAX_DELAY);
}

static void wifi_disable_ap_mode(void)
{
    esp_err_t err = esp_wifi_set_mode(s_setup_only ? WIFI_MODE_NULL : WIFI_MODE_STA);
    if (err != ESP_OK) ESP_LOGW(TAG, "could not disable AP mode: %s", esp_err_to_name(err));
}

esp_err_t wifi_start_ap(void)
{
    xSemaphoreTake(s_ap_lock, portMAX_DELAY);
    const bool was_active = s_ap_active;
    clear_ap_handoff();
    dns_stop_locked();

    wifi_config_t ap_cfg = { 0 };
    size_t ap_ssid_len = strnlen(s_ap_cfg.ssid, sizeof(ap_cfg.ap.ssid));
    memcpy(ap_cfg.ap.ssid, s_ap_cfg.ssid, ap_ssid_len);
    ap_cfg.ap.ssid_len      = (uint8_t)ap_ssid_len;
    ap_cfg.ap.channel       = 1;
    ap_cfg.ap.max_connection = 4;
    if (strlen(s_ap_cfg.password) >= 8) {
        strlcpy((char *)ap_cfg.ap.password, s_ap_cfg.password, sizeof(ap_cfg.ap.password));
        ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    }
    esp_err_t err = esp_wifi_set_mode(s_setup_only ? WIFI_MODE_AP : WIFI_MODE_APSTA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    if (err == ESP_OK) {
        int sock = dns_open_socket();
        if (sock < 0) {
            err = ESP_FAIL;
        } else {
            TaskHandle_t dns_task;
            if (xTaskCreate(dns_server_task, "dns_srv", 4096, (void *)(intptr_t)sock,
                            5, &dns_task) == pdPASS) {
                s_ap_active = true;
                xTaskNotifyGive(dns_task);
            } else {
                close(sock);
                err = ESP_ERR_NO_MEM;
            }
        }
    }

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "AP '%s' (%s) started at 192.168.4.1",
                 s_ap_cfg.ssid, ap_cfg.ap.authmode == WIFI_AUTH_WPA2_PSK ? "WPA2" : "open");
    } else {
        wifi_disable_ap_mode();
        ESP_LOGW(TAG, "could not start AP and captive DNS: %s", esp_err_to_name(err));
    }
    xSemaphoreGive(s_ap_lock);
    if (err == ESP_OK || was_active) notify_ap_status();
    return err;
}

static void wifi_stop_ap_locked(void)
{
    clear_ap_handoff();
    dns_stop_locked();
    wifi_disable_ap_mode();
    ESP_LOGI(TAG, "AP stopped");
}

void wifi_stop_ap(void)
{
    xSemaphoreTake(s_ap_lock, portMAX_DELAY);
    const bool was_active = s_ap_active;
    if (was_active) wifi_stop_ap_locked();
    xSemaphoreGive(s_ap_lock);
    if (was_active) notify_ap_status();
}

bool wifi_ap_is_active(void)
{
    return s_ap_active;
}

static void wifi_ap_load_defaults(wifi_ap_settings_t *cfg)
{
    if (!cfg) return;

    // Apply defaults first — SSID derived from last 3 bytes of AP MAC address
    cfg->enabled = false;
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP) == ESP_OK) {
        snprintf(cfg->ssid, sizeof(cfg->ssid), "SKAC-%02X%02X%02X",
                 mac[3], mac[4], mac[5]);
    } else {
        strlcpy(cfg->ssid, "SKAC-Config", sizeof(cfg->ssid));
    }
    strlcpy(cfg->password, "12345678", sizeof(cfg->password));
}

static esp_err_t wifi_ap_read_config(wifi_ap_settings_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;

    wifi_ap_load_defaults(cfg);
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("ap_cfg", NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    char val[4] = {};
    size_t len  = sizeof(val);
    err = nvs_get_str(nvs, "en", val, &len);
    if (err == ESP_OK) {
        cfg->enabled = (val[0] == '1');
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(nvs);
        return err;
    }

    len = sizeof(cfg->ssid);
    err = nvs_get_str(nvs, "ssid", cfg->ssid, &len);
    if (err == ESP_OK && strlen(cfg->ssid) == 0) {
        strlcpy(cfg->ssid, "SKAC-Config", sizeof(cfg->ssid)); // guard empty
    } else if (err != ESP_ERR_NVS_NOT_FOUND && err != ESP_OK) {
        nvs_close(nvs);
        return err;
    }

    len = sizeof(cfg->password);
    err = nvs_get_str(nvs, "pass", cfg->password, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;

    nvs_close(nvs);
    return err;
}

void wifi_ap_load_config(wifi_ap_settings_t *cfg)
{
    esp_err_t err = wifi_ap_read_config(cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "could not load AP config: %s", esp_err_to_name(err));
    }
}

esp_err_t wifi_ap_save_config(const wifi_ap_settings_t *cfg)
{
    return wifi_ap_apply_config(cfg);
}

static esp_err_t wifi_ap_store_config(const wifi_ap_settings_t *cfg)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("ap_cfg", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = nvs_set_str(nvs, "en", cfg->enabled ? "1" : "0");
    if (err == ESP_OK) err = nvs_set_str(nvs, "ssid", cfg->ssid);
    if (err == ESP_OK) err = nvs_set_str(nvs, "pass", cfg->password);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}

static esp_err_t wifi_ap_apply_config(const wifi_ap_settings_t *cfg)
{
    esp_err_t err = wifi_ap_store_config(cfg);
    if (err != ESP_OK) return err;
    xSemaphoreTake(s_ap_lock, portMAX_DELAY);
    memcpy(&s_ap_cfg, cfg, sizeof(*cfg));
    xSemaphoreGive(s_ap_lock);
    return ESP_OK;
}

struct cJSON *wifi_config_export(wifi_export_view_t view)
{
    cJSON *wifi = cJSON_CreateObject();
    if (!wifi) return NULL;

    char ssid[33] = {0};
    char pass[65] = {0};
    esp_err_t err = wifi_credentials_read(ssid, sizeof(ssid), pass, sizeof(pass));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "could not snapshot WiFi config for export: %s", esp_err_to_name(err));
        cJSON_Delete(wifi);
        return NULL;
    }

    (void)view;
    char server[NTP_SERVER_SIZE], tz[TIMEZONE_SIZE], tz_name[WIFI_TIMEZONE_NAME_SIZE];
    const bool added = cJSON_AddStringToObject(wifi, "ssid", ssid) &&
                       cJSON_AddBoolToObject(wifi, "ssid_set", ssid[0] != '\0') &&
                       cJSON_AddBoolToObject(wifi, "password_set", pass[0] != '\0') &&
                       wifi_ntp_read(server) == ESP_OK &&
                       cJSON_AddStringToObject(wifi, "ntp_server", server) &&
                       (wifi_timezone_read(tz, tz_name) == ESP_OK || (tz[0] = tz_name[0] = 0, true)) &&
                       cJSON_AddStringToObject(wifi, "timezone", tz) &&
                       cJSON_AddStringToObject(wifi, "timezone_name", tz_name) &&
                       cJSON_AddStringToObject(wifi, "web_host", s_web_host) &&
                       cJSON_AddStringToObject(wifi, "hostname", s_hostname);
    memset(pass, 0, sizeof(pass));
    if (!added) {
        cJSON_Delete(wifi);
        return NULL;
    }
    return wifi;
}

struct cJSON *wifi_ap_config_export(void)
{
    cJSON *ap = cJSON_CreateObject();
    if (!ap) return NULL;

    wifi_ap_settings_t cfg;
    esp_err_t err = wifi_ap_read_config(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "could not snapshot AP config for export: %s", esp_err_to_name(err));
        cJSON_Delete(ap);
        return NULL;
    }

    cJSON_AddBoolToObject(ap, "enabled", cfg.enabled);
    cJSON_AddStringToObject(ap, "ssid", cfg.ssid);
    cJSON_AddBoolToObject(ap, "password_set", cfg.password[0] != 0);
    return ap;
}

esp_err_t wifi_scan_export(struct cJSON **out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL;

    wifi_scan_entry_t results[20];
    int n = 0;
    esp_err_t err = wifi_scan_get_results(results, 20, &n);
    if (err != ESP_OK) return err;

    cJSON *arr = cJSON_CreateArray();
    if (!arr) return ESP_ERR_NO_MEM;
    for (int i = 0; i < n; i++) {
        cJSON *item = cJSON_CreateObject();
        if (!item) {
            cJSON_Delete(arr);
            return ESP_ERR_NO_MEM;
        }
        if (!cJSON_AddStringToObject(item, "ssid", results[i].ssid) ||
            !cJSON_AddNumberToObject(item, "rssi", results[i].rssi) ||
            !cJSON_AddItemToArray(arr, item)) {
            cJSON_Delete(item);
            cJSON_Delete(arr);
            return ESP_ERR_NO_MEM;
        }
    }

    *out = arr;
    return ESP_OK;
}

bool wifi_backup_export(struct cJSON *root)
{
    if (!root) return false;
    cJSON *wifi = wifi_config_export(WIFI_EXPORT_VIEW_BACKUP);
    cJSON *ap = wifi_ap_config_export();
    if (!wifi || !ap) {
        if (wifi) cJSON_Delete(wifi);
        if (ap) cJSON_Delete(ap);
        return false;
    }
    if (!cJSON_AddItemToObject(root, "wifi", wifi)) {
        cJSON_Delete(wifi);
        cJSON_Delete(ap);
        return false;
    }
    if (!cJSON_AddItemToObject(root, "ap", ap)) {
        cJSON_Delete(ap);
        return false;
    }
    return true;
}

esp_err_t wifi_backup_import(const struct cJSON *root_obj)
{
    cJSON *root = (cJSON *)root_obj;
    if (!root) return ESP_ERR_INVALID_ARG;

    cJSON *wifi = cJSON_GetObjectItem(root, "wifi");
    if (cJSON_IsObject(wifi)) {
        cJSON *ssid = cJSON_GetObjectItem(wifi, "ssid");
        cJSON *pass = cJSON_GetObjectItem(wifi, "password");
        if (!cJSON_IsString(ssid) || !cJSON_IsString(pass)) {
            return ESP_ERR_INVALID_ARG;
        }

        esp_err_t err = wifi_credentials_write(ssid->valuestring, pass->valuestring);
        if (err != ESP_OK) return err;
    }

    cJSON *ap = cJSON_GetObjectItem(root, "ap");
    if (cJSON_IsObject(ap)) {
        cJSON *enabled = cJSON_GetObjectItem(ap, "enabled");
        cJSON *ssid = cJSON_GetObjectItem(ap, "ssid");
        cJSON *pass = cJSON_GetObjectItem(ap, "password");
        if (!cJSON_IsBool(enabled) || !cJSON_IsString(ssid) || !cJSON_IsString(pass)) {
            return ESP_ERR_INVALID_ARG;
        }

        wifi_ap_settings_t cfg = {0};
        cfg.enabled = cJSON_IsTrue(enabled);
        strlcpy(cfg.ssid, ssid->valuestring, sizeof(cfg.ssid));
        strlcpy(cfg.password, pass->valuestring, sizeof(cfg.password));
        esp_err_t err = wifi_ap_apply_config(&cfg);
        if (err != ESP_OK) return err;
    }

    return ESP_OK;
}

esp_err_t wifi_scan_get_results(wifi_scan_entry_t *results, int max_count, int *out_count)
{
    if (!results || max_count <= 0 || !out_count) {
        return ESP_ERR_INVALID_ARG;
    }

    *out_count = 0;
    esp_err_t err = esp_wifi_scan_start(NULL, true);
    if (err != ESP_OK)
        return err == ESP_ERR_WIFI_STATE ? ESP_ERR_INVALID_STATE : err;

    uint16_t found = 0;
    int copied = 0;
    err = esp_wifi_scan_get_ap_num(&found);
    while (err == ESP_OK && copied < found && copied < max_count) {
        wifi_ap_record_t record;
        err = esp_wifi_scan_get_ap_record(&record);
        if (err == ESP_OK) {
            memcpy(results[copied].ssid, record.ssid, sizeof(results[copied].ssid) - 1);
            results[copied].ssid[sizeof(results[copied].ssid) - 1] = '\0';
            results[copied].rssi = record.rssi;
            ++copied;
        }
    }
    // Each successful read releases one driver record. Release the remainder
    // on truncation or error, including failure to obtain the initial count.
    if (err != ESP_OK || copied < found) {
        esp_err_t cleanup = esp_wifi_clear_ap_list();
        if (err == ESP_OK)
            err = cleanup;
    }
    if (err == ESP_OK)
        *out_count = copied;
    return err;
}

void wifi_allow_station(void)
{
    s_setup_only = false;
    ESP_ERROR_CHECK(esp_wifi_set_mode(s_ap_active ? WIFI_MODE_APSTA : WIFI_MODE_STA));
}
