#!/usr/bin/env python3
"""Fault-inject production BLE startup, readiness, advertising retry and OTA health."""
from pathlib import Path
import subprocess
import tempfile
from test_gpio_lifecycle import extract_function

ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "components/touch_manager/touch_manager.c").read_text()
FUNCTIONS = [
    "static size_t connected_count(void)",
    "static void expire_connection(void *argument)",
    "static void set_advertise_failed(bool failed)",
    "static void advertise(void)\n{",
    "static void synced(void)",
    "static void reset(int reason)",
    "static esp_err_t start_ble(void)",
    "bool touch_manager_healthy(void)",
]

SHIM = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_MAC_BT 1
#define portMAX_DELAY UINT32_MAX
#define ESP_LOGW(tag, ...) (++warnings)
#define ESP_LOGI(tag, ...) ((void)0)
#define TOUCH_KEYPADS_MAX 3
#define CONFIG_BT_NIMBLE_MAX_CONNECTIONS 3
#define BLE_ERR_REM_USER_CONN_TERM 0x13
#define BLE_HS_FOREVER INT32_MAX
#define BLE_HS_EALREADY 2
#define BLE_HS_EBUSY 15
#define BLE_HS_ADV_F_DISC_GEN 0x02
#define BLE_HS_ADV_F_BREDR_UNSUP 0x04
#define BLE_GAP_CONN_MODE_UND 1
#define BLE_GAP_DISC_MODE_GEN 2

typedef void *SemaphoreHandle_t;
typedef struct { int unused; } ble_uuid128_t;
typedef struct { uint64_t deadline_ms; } skac_touch_session_t;
typedef struct ble_gap_event ble_gap_event_t;
typedef struct timer *esp_timer_handle_t;
typedef struct { void (*callback)(void *); const char *name; } esp_timer_create_args_t;
struct ble_hs_adv_fields {
    uint8_t flags; const ble_uuid128_t *uuids128; uint8_t num_uuids128, uuids128_is_complete;
    const uint8_t *mfg_data; uint8_t mfg_data_len;
};
struct ble_gap_adv_params { int conn_mode, disc_mode; };
static struct { void (*sync_cb)(void); void (*reset_cb)(int); } ble_hs_cfg;

typedef struct {
    bool connected, subscribed, removing;
    uint16_t connection;
    skac_touch_session_t session;
} keypad_t;
static struct {
    SemaphoreHandle_t mutex;
    bool ready, scanning, storage_error, pairing, account_loading, account_ready;
    bool advertise_failed;
    int account;
    size_t device_count, keypad_count;
    uint64_t account_expiry, next_battery_scan_ms;
    uint8_t address_type;
    struct { uint32_t reset_aborts; uint64_t started_ms, last_duration_ms; int last_stop_reason; } scan_metrics;
    keypad_t keypads[TOUCH_KEYPADS_MAX];
} state;

static int mutex_token, warnings, lock_depth;
static const int services[1];
static const ble_uuid128_t service_uuid;
static esp_err_t nimble_init_result, timer_create_result, timer_start_result;
static int gatt_add_result, adv_start_results[4];
static unsigned adv_start_calls, adv_stop_calls, deinit_calls, timer_deletes, host_starts, scans;
static bool adv_active, timer_exists, timer_running, timer_running_at_host_start;
static void (*timer_callback)(void *);
static struct timer { int unused; } timer_object;
static uint64_t clock_ms = 1000;

static uint64_t now_ms(void) { return clock_ms; }
static int xSemaphoreTake(SemaphoreHandle_t mutex, uint32_t wait)
{ assert(mutex == &mutex_token && wait == portMAX_DELAY && lock_depth == 0); ++lock_depth; return 1; }
static int xSemaphoreGive(SemaphoreHandle_t mutex)
{ assert(mutex == &mutex_token && lock_depth == 1); --lock_depth; return 1; }
static int gap(ble_gap_event_t *event, void *arg) { (void)event; (void)arg; return 0; }
static void host(void *arg) { (void)arg; }
static void advertise(void);
static esp_err_t touch_manager_scan(void) { assert(lock_depth == 0); ++scans; return ESP_OK; }
static void skac_touch_clear(skac_touch_session_t *session) { memset(session, 0, sizeof(*session)); }
static void skac_crypto_zero(void *data, size_t size) { memset(data, 0, size); }
static void ble_gap_terminate(uint16_t handle, int reason) { (void)handle; assert(reason == 0x13); }
static int ble_hs_id_infer_auto(int privacy, uint8_t *type) { (void)privacy; *type = 0; return 0; }
static int ble_gap_adv_active(void) { assert(lock_depth == 0); return adv_active; }
static int ble_gap_adv_stop(void) { ++adv_stop_calls; adv_active = false; return 0; }
static int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *fields) { assert(fields->num_uuids128 == 1); return 0; }
static int ble_gap_adv_rsp_set_fields(const struct ble_hs_adv_fields *fields) { assert(fields->mfg_data_len == 9); return 0; }
static int ble_gap_adv_start(uint8_t type, const void *direct, int32_t duration,
                             const struct ble_gap_adv_params *parameters,
                             int (*callback)(ble_gap_event_t *, void *), void *arg)
{
    (void)type; (void)direct; (void)duration; (void)callback; (void)arg;
    assert(parameters->conn_mode == BLE_GAP_CONN_MODE_UND);
    const int result = adv_start_calls < 4 ? adv_start_results[adv_start_calls] : 0;
    ++adv_start_calls;
    if (!result) adv_active = true;
    return result;
}
static esp_err_t esp_read_mac(uint8_t *mac, int type) { assert(type == ESP_MAC_BT); memset(mac, 1, 6); return ESP_OK; }
static esp_err_t esp_iface_mac_addr_set(const uint8_t *mac, int type)
{ assert(type == ESP_MAC_BT && mac[0] == 0xb0 && mac[1] == 0xe9 && mac[2] == 0xfe); return ESP_OK; }
static esp_err_t nimble_port_init(void) { return nimble_init_result; }
static esp_err_t nimble_port_deinit(void) { ++deinit_calls; return ESP_OK; }
static void nimble_port_freertos_init(void (*task)(void *))
{ assert(task == host); ++host_starts; timer_running_at_host_start = timer_running; }
static void ble_svc_gap_init(void) {}
static void ble_svc_gatt_init(void) {}
static int ble_svc_gap_device_name_set(const char *name) { assert(!strcmp(name, "SKAC")); return 0; }
static int ble_gatts_count_cfg(const int *defs) { assert(defs == services); return 0; }
static int ble_gatts_add_svcs(const int *defs) { assert(defs == services); return gatt_add_result; }
static esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *handle)
{
    if (timer_create_result != ESP_OK) return timer_create_result;
    timer_callback = args->callback; timer_exists = true; *handle = &timer_object; return ESP_OK;
}
static esp_err_t esp_timer_start_periodic(esp_timer_handle_t handle, uint64_t period)
{
    assert(handle == &timer_object && period == 1000000);
    if (timer_start_result == ESP_OK) timer_running = true;
    return timer_start_result;
}
static esp_err_t esp_timer_delete(esp_timer_handle_t handle)
{ assert(handle == &timer_object && !timer_running); timer_exists = false; ++timer_deletes; return ESP_OK; }
'''

CASES = r'''
static void reset_fixture(void)
{
    memset(&state, 0, sizeof(state));
    state.mutex = &mutex_token;
    state.keypad_count = 1; // One association: advertising is eligible once ready.
    nimble_init_result = timer_create_result = timer_start_result = ESP_OK;
    gatt_add_result = 0; memset(adv_start_results, 0, sizeof(adv_start_results));
    adv_start_calls = adv_stop_calls = deinit_calls = timer_deletes = host_starts = scans = 0;
    adv_active = timer_exists = timer_running = timer_running_at_host_start = false;
    timer_callback = NULL; expiry_timer = NULL; warnings = lock_depth = 0;
    ble_hs_cfg.sync_cb = NULL; ble_hs_cfg.reset_cb = NULL;
}

static void assert_failed_start_released(void)
{
    assert(!host_starts && !timer_exists && !timer_running && expiry_timer == NULL);
    assert(!state.ready && !touch_manager_healthy());
}

static void test_timer_create_failure(void)
{
    reset_fixture(); timer_create_result = ESP_ERR_NO_MEM;
    assert(start_ble() == ESP_ERR_NO_MEM);
    assert(deinit_calls == 1 && !timer_deletes);
    assert_failed_start_released();
}

static void test_timer_start_failure(void)
{
    reset_fixture(); timer_start_result = ESP_FAIL;
    assert(start_ble() == ESP_FAIL);
    assert(deinit_calls == 1 && timer_deletes == 1);
    assert_failed_start_released();
}

static void test_gatt_failure_and_init_failure(void)
{
    reset_fixture(); gatt_add_result = 1;
    assert(start_ble() == ESP_FAIL && deinit_calls == 1 && !timer_callback);
    assert_failed_start_released();
    reset_fixture(); nimble_init_result = ESP_ERR_NO_MEM;
    assert(start_ble() == ESP_ERR_NO_MEM && !deinit_calls && !timer_callback);
    assert_failed_start_released();
}

static void test_ready_only_after_complete_start(void)
{
    reset_fixture();
    assert(!touch_manager_healthy());
    // Before host start, periodic work must not scan or advertise.
    assert(start_ble() == ESP_OK && host_starts == 1 && timer_running_at_host_start);
    assert(timer_callback == expire_connection && ble_hs_cfg.sync_cb == synced && !deinit_calls);
    timer_callback(NULL);
    assert(!scans && !adv_start_calls && !touch_manager_healthy());
    ble_hs_cfg.sync_cb();
    assert(state.ready && adv_active && adv_start_calls == 1 && touch_manager_healthy());
    state.storage_error = true; assert(!touch_manager_healthy());
}

static void test_transient_advertising_failure_recovers(void)
{
    reset_fixture();
    assert(start_ble() == ESP_OK);
    adv_start_results[0] = BLE_HS_EBUSY;
    ble_hs_cfg.sync_cb();
    assert(state.ready && !adv_active && state.advertise_failed && warnings == 1);
    assert(!touch_manager_healthy()); // OTA confirmation waits.
    timer_callback(NULL);
    assert(adv_active && adv_start_calls == 2 && !state.advertise_failed && touch_manager_healthy());
    timer_callback(NULL);
    assert(adv_start_calls == 2 && warnings == 1); // No retry when not failed.
}

static void test_persistent_failure_logs_once_and_ineligible_clears(void)
{
    reset_fixture();
    assert(start_ble() == ESP_OK);
    adv_start_results[0] = adv_start_results[1] = adv_start_results[2] = BLE_HS_EBUSY;
    ble_hs_cfg.sync_cb(); timer_callback(NULL); timer_callback(NULL);
    assert(adv_start_calls == 3 && warnings == 1 && !touch_manager_healthy());
    state.keypad_count = 0; // Association removed: advertising no longer eligible.
    timer_callback(NULL);
    assert(adv_start_calls == 3 && !state.advertise_failed && touch_manager_healthy());
}

static void test_already_advertising_is_success_and_reset_resyncs(void)
{
    reset_fixture();
    assert(start_ble() == ESP_OK);
    adv_start_results[0] = BLE_HS_EALREADY;
    ble_hs_cfg.sync_cb();
    assert(!state.advertise_failed && touch_manager_healthy());
    adv_start_results[1] = BLE_HS_EBUSY; adv_active = false;
    ble_hs_cfg.sync_cb(); assert(state.advertise_failed);
    ble_hs_cfg.reset_cb(1);
    assert(!state.ready && !state.advertise_failed && !touch_manager_healthy());
    timer_callback(NULL); assert(adv_start_calls == 2); // No retry while the host is down.
    ble_hs_cfg.sync_cb(); assert(adv_active && touch_manager_healthy());
}

int main(void)
{
    test_timer_create_failure();
    test_timer_start_failure();
    test_gatt_failure_and_init_failure();
    test_ready_only_after_complete_start();
    test_transient_advertising_failure_recovers();
    test_persistent_failure_logs_once_and_ineligible_clears();
    test_already_advertising_is_success_and_reset_resyncs();
    return 0;
}
'''


def main() -> None:
    functions = "\n".join(extract_function(SOURCE, signature) for signature in FUNCTIONS)
    timer = "static esp_timer_handle_t expiry_timer;"
    assert timer in SOURCE
    with tempfile.TemporaryDirectory(prefix="skac-touch-ble-") as tmp:
        c_path = Path(tmp) / "touch_ble_startup.c"
        binary = Path(tmp) / "touch_ble_startup"
        c_path.write_text(SHIM + timer + "\n" + functions + CASES)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                        str(c_path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    print("PASS BLE startup cleanup, readiness, advertising retry and OTA health")


if __name__ == "__main__":
    main()
