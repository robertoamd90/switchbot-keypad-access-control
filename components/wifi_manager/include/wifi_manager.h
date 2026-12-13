// SPDX-License-Identifier: GPL-3.0-only
// Adapted from robertoamd90/blu-button-bridge at
// bf5822b2f4822e2722da7d9a2818482e5dfdd87b. See THIRD_PARTY_NOTICES.md.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

struct cJSON;

#define WIFI_STATUS_LIST \
    X(NOT_CONFIG, "not config") \
    X(DISABLED,   "disabled")   \
    X(CONNECTING, "connecting") \
    X(ERROR,      "error")      \
    X(UP,         "up")

typedef enum {
#define X(name, str) WIFI_STATUS_##name,
    WIFI_STATUS_LIST
#undef X
} wifi_status_t;

typedef void (*wifi_status_cb_t)(wifi_status_t status);
typedef void (*wifi_ap_status_cb_t)(bool active);

const char *wifi_status_str(wifi_status_t s);

// Initializes the WiFi stack and starts any saved STA/AP connectivity in the background.
// Call once from app_main.
void wifi_init(bool setup_only);
void wifi_allow_station(void);

// Returns the current WiFi state.
wifi_status_t wifi_get_status(void);

// Returns the current STA IPv4 address when one is assigned.
// Nonzero while online. Changes across station reconnects. Lock-free read.
uint32_t wifi_station_session(void);
bool wifi_get_sta_ip(char *buf, size_t len);

// Returns true when the most recent join attempt failed with a config-related error.
bool wifi_get_error_latched(void);

// Returns true when the AP is active and auto-managed, so the web UI can offer the temporary handoff page.
bool wifi_should_offer_ap_handoff(void);

// Arms the temporary AP handoff grace window used by the web UI.
// Returns true when the next successful join should delay AP shutdown briefly.
bool wifi_arm_ap_handoff(void);

// Completes an in-progress AP handoff and closes the auto-managed AP immediately.
void wifi_complete_ap_handoff(void);

// Registers a callback invoked whenever the WiFi connection status changes.
void wifi_set_status_callback(wifi_status_cb_t cb);

// Registers a callback invoked whenever the SoftAP active state changes.
void wifi_set_ap_status_callback(wifi_ap_status_cb_t cb);

// Disconnects from WiFi (credentials remain stored in NVS).
void wifi_disconnect(void);

// Erases WiFi credentials from NVS.
esp_err_t wifi_clean_credentials(void);

// Saves credentials to NVS and starts connecting in the background (for programmatic use, e.g. web API).
// If password_provided is false, preserves the password already stored in NVS when possible.
// If password_provided is true, pass may be empty to configure an open network.
esp_err_t wifi_connect_api(const char *ssid, const char *pass, bool password_provided);

// Result entry for a WiFi scan.
typedef struct {
    char ssid[33];
    int  rssi;
} wifi_scan_entry_t;

// Access Point configuration.
typedef struct {
    bool  enabled;       // true = AP always on; false = automatic management
    char  ssid[33];      // network name (default "SKAC-XXXXXX")
    char  password[65];  // WPA2 password (min 8 chars); empty = open network
} wifi_ap_settings_t;

typedef enum {
    WIFI_EXPORT_VIEW_FE = 0,
    WIFI_EXPORT_VIEW_BACKUP = 1,
} wifi_export_view_t;

// Loads AP configuration from NVS (applies defaults if not found).
void wifi_ap_load_config(wifi_ap_settings_t *cfg);

// Saves AP configuration to NVS and updates the in-memory copy.
esp_err_t wifi_ap_save_config(const wifi_ap_settings_t *cfg);

// Starts the configured SoftAP and its captive-portal DNS server.
esp_err_t wifi_start_ap(void);

// Stops the AP and leaves the station available outside setup-only mode.
void wifi_stop_ap(void);

// Returns true if the AP is active.
bool wifi_ap_is_active(void);

// Exports the STA WiFi config payload for the requested consumer view.
// `WIFI_EXPORT_VIEW_FE` redacts the password and adds FE-only flags.
// `WIFI_EXPORT_VIEW_BACKUP` also redacts all stored secrets in SKAC.
struct cJSON *wifi_config_export(wifi_export_view_t view);

// Exports the AP config payload used by the web API and backup payloads.
struct cJSON *wifi_ap_config_export(void);

// Persist a hostname or IPv4 address and notify the network worker.
esp_err_t wifi_ntp_save(const char *server);
// POSIX TZ rule for access schedules (for example "CET-1CEST,M3.5.0,M10.5.0/3").
// Save only persists it; access_manager_set_timezone() applies it.
// The optional name is the browser's IANA label (for example "Europe/Rome"),
// kept only for display: the board needs no time-zone database.
#define WIFI_TIMEZONE_SIZE 64
#define WIFI_TIMEZONE_NAME_SIZE 48
esp_err_t wifi_timezone_save(const char *timezone, const char *name);
// Strict POSIX TZ syntax check (the rule save applies).
bool wifi_timezone_valid(const char *timezone);
// Saved rule, or "UTC0" when none is saved; name may be NULL ("" when custom).
esp_err_t wifi_timezone_read(char timezone[WIFI_TIMEZONE_SIZE], char *name);
// Optional extra name the web server accepts in the Host header, besides the
// controller's IP addresses and hostname (ADR-044). "" clears it.
#define WIFI_WEB_HOST_SIZE 64
esp_err_t wifi_web_host_save(const char *name);
// Saved name ("" when none). Cached in RAM, safe to call per request.
const char *wifi_web_host(void);
// DHCP hostname, skac-xxxxxx.
const char *wifi_device_hostname(void);
// Seconds since the last NTP synchronization, -1 when none yet.
int32_t wifi_ntp_synced_ago_s(void);

// Exports the WiFi scan result array used by the web API.
// Returns ESP_OK and stores a caller-owned cJSON array in *out on success.
esp_err_t wifi_scan_export(struct cJSON **out);

// Schedule one scan on the Wi-Fi worker. The callback owns the result and runs
// once on that worker. ESP_ERR_INVALID_STATE means another request owns the scan.
typedef void (*wifi_scan_done_fn)(void *context, esp_err_t error, struct cJSON *networks);
bool wifi_scan_pending(void);
esp_err_t wifi_scan_request(wifi_scan_done_fn done, void *context);

// Appends the redacted WiFi module backup payload (`wifi` and `ap`) to root.
// Returns false on JSON allocation/ownership failure.
bool wifi_backup_export(struct cJSON *root);

// Applies the WiFi module backup payload from a top-level backup object.
esp_err_t wifi_backup_import(const struct cJSON *root);

// Performs a WiFi scan and fills results[0..max_count-1].
// Returns ESP_OK on success and writes the number of networks to out_count.
esp_err_t wifi_scan_get_results(wifi_scan_entry_t *results, int max_count, int *out_count);
