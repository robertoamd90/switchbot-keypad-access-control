// SPDX-License-Identifier: GPL-3.0-only
// Independently authored native IDF transport. Wire facts: PROTOCOL_RESEARCH.md.
#include "touch_manager.h"
#include "skac_touch.h"
#include "touch_pair.h"
#include "touch_cloud.h"
#include "touch_store.h"
#include "access_manager.h"
#include "skac_console.h"
_Static_assert(SKAC_DIAG_TOUCH_REJECT_INTERNAL-SKAC_DIAG_TOUCH_REJECT_EXPIRED==
               SKAC_TOUCH_REJECT_INTERNAL-SKAC_TOUCH_REJECT_EXPIRED,"console reject codes follow skac_touch_reject_t");
#include "skac_resources.h"
#include "wifi_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nvs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define NEARBY_MAX 8
#define EVENTS_MAX 12
typedef struct { ble_addr_t address; int8_t rssi; int battery; } nearby_t;
typedef struct {
    touch_device_record_t record;
    bool connected, subscribed, event_seen, removing;
    uint16_t connection;
    uint64_t battery_seen_ms, connected_ms;
    uint32_t rejected, connects;
    int8_t scan_rssi; // last battery-scan RSSI, 0 = not seen
    skac_touch_session_t session;
} keypad_t;
typedef struct {
    uint32_t sequence, generation;
    uint64_t uptime;
    uint32_t link_ms, connects; // BLE connect -> event; connections opened for it (0: same link)
    int8_t rssi;                // connection RSSI at the event, 0 = unavailable
    skac_touch_event_t event;
    uint8_t mac[6];
    char name[TOUCH_NAME_SIZE];
} event_t;
typedef struct {
    uint32_t requests, started, completed, stop_failures, start_failures, reset_aborts;
    uint32_t blocked_not_ready, blocked_scanning, blocked_pairing;
    uint32_t blocked_account_loading, blocked_connected;
    uint32_t candidate_reports, nearby_overflow_reports;
    uint64_t started_ms, last_duration_ms;
    int last_stop_reason;
} scan_metrics_t;
typedef struct {
    uint8_t mac[6];
    uint32_t generation, rejected;
    uint64_t battery_seen_ms;
    int battery;
    int8_t scan_rssi;
    bool connected, event_seen;
    char name[TOUCH_NAME_SIZE];
} keypad_export_t;
static struct {
    SemaphoreHandle_t mutex;
    bool ready, scanning, storage_error, pairing, removing, account_loading, account_ready;
    bool advertise_failed;
    uint32_t generation;
    touch_cloud_session_t account;
    touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX];
    size_t device_count;
    uint64_t account_expiry, next_battery_scan_ms;
    char pair_status[160];
    unsigned pair_step;
    bool event_seen, pair_failed;
    uint8_t address_type;
    uint16_t notify_handle;
    scan_metrics_t scan_metrics;
    keypad_t keypads[TOUCH_KEYPADS_MAX];
    size_t keypad_count, pair_slot;
    uint8_t pair_mac[6];
    nearby_t nearby[NEARBY_MAX];
    size_t nearby_count, event_count;
    event_t events[EVENTS_MAX];
    uint32_t sequence, rejected;
} state;
typedef struct { ble_addr_t target; size_t slot; char email[129], password[129], name[64]; } pair_request_t;

static const ble_uuid128_t service_uuid=BLE_UUID128_INIT(
    0x1b,0xc5,0xd5,0xa5,0x02,0x00,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0x00,0x0d,0xa2,0xcb);
static const ble_uuid128_t rx_uuid=BLE_UUID128_INIT(
    0x1b,0xc5,0xd5,0xa5,0x02,0x00,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0x02,0x00,0xa2,0xcb);
static const ble_uuid128_t tx_uuid=BLE_UUID128_INIT(
    0x1b,0xc5,0xd5,0xa5,0x02,0x00,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0x03,0x00,0xa2,0xcb);
static int gap(struct ble_gap_event *event, void *arg);
static void advertise(void);
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time()/1000; }
static size_t connected_count(void)
{
    size_t count=0;for(size_t i=0;i<state.keypad_count;i++)if(state.keypads[i].connected)++count;return count;
}
static void expire_connection(void *argument)
{
    (void)argument;
    uint16_t expired[TOUCH_KEYPADS_MAX];size_t count=0;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    for(size_t i=0;i<state.keypad_count;i++) {
        keypad_t *keypad=&state.keypads[i];
        if(keypad->connected && now_ms()>=keypad->session.deadline_ms)expired[count++]=keypad->connection;
    }
    if(state.account_ready && now_ms()>=state.account_expiry && !state.pairing && !state.account_loading) {
        state.account_ready=false;state.device_count=0;skac_crypto_zero(&state.account,sizeof(state.account));
    }
    const bool scan=state.ready && state.keypad_count && !state.scanning && !state.pairing &&
        !state.account_loading && !connected_count() && now_ms()>=state.next_battery_scan_ms;
    // A failed start may have no later GAP event to retry it.
    const bool retry_advertising=state.ready && state.advertise_failed;
    xSemaphoreGive(state.mutex);
    for(size_t i=0;i<count;i++)ble_gap_terminate(expired[i],BLE_ERR_REM_USER_CONN_TERM);
    if(retry_advertising)advertise();
    if(scan)touch_manager_scan();
}
static void set_advertise_failed(bool failed)
{
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    const bool first=failed && !state.advertise_failed;
    state.advertise_failed=failed;
    xSemaphoreGive(state.mutex);
    if(first)ESP_LOGW("touch","Advertising unavailable; retrying");
}
static void advertise(void)
{
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    // Reserve one connection for the active provisioning client. Existing
    // keypad links continue; there is no global single-keypad connected gate.
    const bool available=state.ready && state.keypad_count &&
        connected_count()+(state.pairing ? 1u : 0u)<CONFIG_BT_NIMBLE_MAX_CONNECTIONS;
    xSemaphoreGive(state.mutex);
    if(!available) {if(ble_gap_adv_active())ble_gap_adv_stop();set_advertise_failed(false);return;}
    if(ble_gap_adv_active()){set_advertise_failed(false);return;}
    struct ble_hs_adv_fields fields={0};
    static const uint8_t manufacturer[]={0x27,0x09,0,0x10,0xa5,0xb8,0,0,0};
    fields.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128=&service_uuid;fields.num_uuids128=1;fields.uuids128_is_complete=1;
    int result=ble_gap_adv_set_fields(&fields);
    if(!result) {
        memset(&fields,0,sizeof(fields));fields.mfg_data=manufacturer;fields.mfg_data_len=sizeof(manufacturer);
        result=ble_gap_adv_rsp_set_fields(&fields);
    }
    struct ble_gap_adv_params parameters={.conn_mode=BLE_GAP_CONN_MODE_UND,.disc_mode=BLE_GAP_DISC_MODE_GEN};
    if(!result)result=ble_gap_adv_start(state.address_type,NULL,BLE_HS_FOREVER,&parameters,gap,NULL);
    set_advertise_failed(result && result!=BLE_HS_EALREADY);
}
static int access_frame(uint16_t connection, uint16_t attribute,
                       struct ble_gatt_access_ctxt *context, void *arg)
{
    (void)attribute; (void)arg;
    if (context->op!=BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_READ_NOT_PERMITTED;
    uint8_t frame[SKAC_TOUCH_FRAME_MAX]; uint16_t length=0;
    if (OS_MBUF_PKTLEN(context->om)>sizeof(frame) ||
        ble_hs_mbuf_to_flat(context->om,frame,sizeof(frame),&length)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    skac_touch_reply_t reply;
    int8_t rssi=0; // read for 12-byte action frames only, not for polls
    if(length==12&&(ble_gap_conn_rssi(connection,&rssi)||rssi==127))rssi=0;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    keypad_t *keypad=NULL;
    for(size_t i=0;i<state.keypad_count;i++)if(!state.keypads[i].removing && state.keypads[i].connected && state.keypads[i].connection==connection) {
        keypad=&state.keypads[i];break;
    }
    const bool active=keypad && keypad->subscribed;
    const skac_result_t result=active ?
        skac_touch_receive(&keypad->session,frame,length,now_ms(),&reply) : SKAC_DENIED;
    if(result!=SKAC_OK) {
        // Category only, in skac_touch_reject_t order; never frame contents.
        skac_console_emit(active && keypad->session.reason ?
            (skac_diagnostic_code_t)(SKAC_DIAG_TOUCH_REJECT_EXPIRED+keypad->session.reason-SKAC_TOUCH_REJECT_EXPIRED) :
            SKAC_DIAG_INPUT_REJECTED,now_ms());
        ++state.rejected;if(keypad)++keypad->rejected;
        xSemaphoreGive(state.mutex);skac_crypto_zero(frame,sizeof(frame));
        ble_gap_terminate(connection,BLE_ERR_REM_USER_CONN_TERM);return BLE_ATT_ERR_UNLIKELY;
    }
    if(reply.recognized) {
        skac_console_emit(SKAC_DIAG_KEYPAD_EVENT_RECEIVED,now_ms());
        access_manager_event(keypad->record.mac,keypad->record.generation,(unsigned)reply.event.method,reply.event.reference);
        if(!memcmp(state.pair_mac,keypad->record.mac,6))state.event_seen=true;
        keypad->event_seen=true;
        event_t item={.sequence=++state.sequence,.generation=keypad->record.generation,.uptime=now_ms(),.event=reply.event,
            .link_ms=(uint32_t)(now_ms()-keypad->connected_ms),.connects=keypad->connects,.rssi=rssi};
        keypad->connects=0;
        memcpy(item.mac,keypad->record.mac,6);snprintf(item.name,sizeof(item.name),"%s",keypad->record.name);
        if(state.event_count==EVENTS_MAX) {memmove(state.events,state.events+1,(EVENTS_MAX-1)*sizeof(event_t));--state.event_count;}
        state.events[state.event_count++]=item;
    }
    xSemaphoreGive(state.mutex);
    struct os_mbuf *message=ble_hs_mbuf_from_flat(reply.bytes,(uint16_t)reply.length);
    const int sent=message ? ble_gatts_notify_custom(connection,state.notify_handle,message) : BLE_HS_ENOMEM;
    skac_crypto_zero(frame,sizeof(frame));skac_crypto_zero(&reply,sizeof(reply));
    return sent ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
}

static const struct ble_gatt_chr_def characteristics[]={
    {.uuid=&rx_uuid.u,.access_cb=access_frame,.flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP},
    {.uuid=&tx_uuid.u,.access_cb=access_frame,.flags=BLE_GATT_CHR_F_NOTIFY,.val_handle=&state.notify_handle},
    {0}
};
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&service_uuid.u,.characteristics=characteristics},{0}
};
static void discovered(const struct ble_gap_disc_desc *discovery)
{
    // Parse bounded AD elements directly; do not classify other models as Touch.
    // 0x79 is shared by Keypad/Touch; exact physical compatibility remains a validation claim.
    const uint8_t *data=discovery->data; const size_t size=discovery->length_data;
    int battery=-1; bool candidate=false;
    for (size_t offset=0;offset<size;) {
        const size_t length=data[offset];
        if (!length || length>size-offset-1) break;
        if (length>=4 && data[offset+1]==0x16 &&
            ((data[offset+2]==0x3d && data[offset+3]==0xfd) ||
             (data[offset+2]==0 && data[offset+3]==0x0d)) &&
            (data[offset+4]&0x7f)==0x79) {
            candidate=true;
            if (length>=6 && (data[offset+6]&0x7f)<=100) battery=data[offset+6]&0x7f;
        }
        offset+=length+1;
    }
    if (!candidate) return;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if(state.scanning)++state.scan_metrics.candidate_reports;
    for(size_t i=0;i<state.keypad_count;i++)if(!memcmp(state.keypads[i].record.mac,discovery->addr.val,6)) {
        state.keypads[i].scan_rssi=discovery->rssi;
        if(battery>=0){state.keypads[i].record.battery=battery;state.keypads[i].battery_seen_ms=now_ms();}
    }
    size_t index;
    for (index=0;index<state.nearby_count;index++)
        if (!memcmp(&state.nearby[index].address,&discovery->addr,sizeof(ble_addr_t))) break;
    if (index<NEARBY_MAX) {
        state.nearby[index]=(nearby_t){.address=discovery->addr,.rssi=discovery->rssi,.battery=battery};
        if (index==state.nearby_count) ++state.nearby_count;
    } else ++state.scan_metrics.nearby_overflow_reports;
    xSemaphoreGive(state.mutex);
}
static int gap(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_DISC: discovered(&event->disc); break;
        case BLE_GAP_EVENT_DISC_COMPLETE:
            xSemaphoreTake(state.mutex,portMAX_DELAY);
            if(state.scanning) {
                state.scanning=false;
                ++state.scan_metrics.completed;
                state.scan_metrics.last_duration_ms=now_ms()-state.scan_metrics.started_ms;
                state.scan_metrics.last_stop_reason=event->disc_complete.reason;
                if(event->disc_complete.reason)++state.scan_metrics.stop_failures;
            }
            xSemaphoreGive(state.mutex); break;
        case BLE_GAP_EVENT_CONNECT:
            if(!event->connect.status) {
                struct ble_gap_conn_desc descriptor;
                if(ble_gap_conn_find(event->connect.conn_handle,&descriptor))break;
                uint8_t nonce[12];esp_fill_random(nonce,sizeof(nonce));bool accepted=false;
                xSemaphoreTake(state.mutex,portMAX_DELAY);
                for(size_t i=0;i<state.keypad_count;i++) {
                    keypad_t *keypad=&state.keypads[i];
                    if(!keypad->removing && !(state.pairing && i==state.pair_slot) &&
                       !memcmp(descriptor.peer_id_addr.val,keypad->record.mac,6) && !keypad->connected) {
                        keypad->connection=event->connect.conn_handle;keypad->connected=true;keypad->subscribed=false;
                        // Count only reconnections close together (retries), not idle hours.
                        if(now_ms()-keypad->connected_ms>10000)keypad->connects=0;
                        keypad->connected_ms=now_ms();++keypad->connects;
                        skac_touch_begin(&keypad->session,keypad->record.key,nonce,now_ms());accepted=true;break;
                    }
                }
                xSemaphoreGive(state.mutex);skac_crypto_zero(nonce,sizeof(nonce));
                if(!accepted)ble_gap_terminate(event->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
            }
            advertise();break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            xSemaphoreTake(state.mutex,portMAX_DELAY);
            for(size_t i=0;i<state.keypad_count;i++)if(state.keypads[i].connected &&
                event->subscribe.conn_handle==state.keypads[i].connection && event->subscribe.attr_handle==state.notify_handle)
                state.keypads[i].subscribed=event->subscribe.cur_notify;
            xSemaphoreGive(state.mutex);break;
        case BLE_GAP_EVENT_DISCONNECT:
            xSemaphoreTake(state.mutex,portMAX_DELAY);
            for(size_t i=0;i<state.keypad_count;i++)if(state.keypads[i].connected &&
                state.keypads[i].connection==event->disconnect.conn.conn_handle) {
                state.keypads[i].connected=false;state.keypads[i].subscribed=false;skac_touch_clear(&state.keypads[i].session);
            }
            xSemaphoreGive(state.mutex);advertise();break;
        default: break;
    }
    return 0;
}
static void synced(void)
{
    if (ble_hs_id_infer_auto(0,&state.address_type)) return;
    xSemaphoreTake(state.mutex,portMAX_DELAY); state.ready=true; state.next_battery_scan_ms=now_ms()+3000; xSemaphoreGive(state.mutex);
    advertise(); ESP_LOGI("touch","BLE ready; diagnostic outputs only");
}
static void reset(int reason)
{
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    state.ready=false;
    state.advertise_failed=false;
    if(state.scanning) {
        state.scanning=false;
        ++state.scan_metrics.reset_aborts;
        state.scan_metrics.last_duration_ms=now_ms()-state.scan_metrics.started_ms;
        state.scan_metrics.last_stop_reason=reason;
    }
    for(size_t i=0;i<state.keypad_count;i++){state.keypads[i].connected=false;state.keypads[i].subscribed=false;skac_touch_clear(&state.keypads[i].session);}
    xSemaphoreGive(state.mutex);
}
static void host(void *arg) { (void)arg; nimble_port_run(); nimble_port_freertos_deinit(); }
static esp_timer_handle_t expiry_timer;
static esp_err_t start_ble(void)
{
    // Change BLE interface only. Never alter Wi-Fi/AP MAC or the Mac's network.
    uint8_t address[6]; esp_err_t result=esp_read_mac(address,ESP_MAC_BT);
    if (result!=ESP_OK) return result;
    address[0]=0xb0; address[1]=0xe9; address[2]=0xfe;
    result=esp_iface_mac_addr_set(address,ESP_MAC_BT); if (result!=ESP_OK) return result;
    // Keyed advertising remains off until a separately verified association.
    result=nimble_port_init(); if (result!=ESP_OK) return result;
    ble_hs_cfg.sync_cb=synced; ble_hs_cfg.reset_cb=reset;
    ble_svc_gap_init(); ble_svc_gatt_init();
    if (ble_svc_gap_device_name_set("SKAC") || ble_gatts_count_cfg(services) || ble_gatts_add_svcs(services))
        result=ESP_FAIL;
    const esp_timer_create_args_t timer_configuration={.callback=expire_connection,.name="touch-expiry"};
    if (result==ESP_OK) result=esp_timer_create(&timer_configuration,&expiry_timer);
    if (result==ESP_OK && (result=esp_timer_start_periodic(expiry_timer,1000000))!=ESP_OK) {
        esp_timer_delete(expiry_timer); expiry_timer=NULL;
    }
    if (result!=ESP_OK) { (void)nimble_port_deinit(); return result; }
    // Host sync is the only path to ready, so it follows every startup resource.
    nimble_port_freertos_init(host);
    return ESP_OK;
}
esp_err_t touch_manager_start(void)
{
    state.mutex=xSemaphoreCreateMutex(); if (!state.mutex) return ESP_ERR_NO_MEM;
    nvs_handle_t settings;
    esp_err_t stored=nvs_open("touch",NVS_READONLY,&settings);
    if(stored==ESP_OK) {
        const esp_err_t counter=nvs_get_u32(settings,"generation",&state.generation);
        if(counter!=ESP_OK && counter!=ESP_ERR_NVS_NOT_FOUND)state.storage_error=true;
        uint8_t wire[TOUCH_DEVICES_WIRE_MAX]={0};size_t size=sizeof(wire);touch_devices_t records;
        stored=nvs_get_blob(settings,"keypads",wire,&size);
        if(stored==ESP_OK && touch_devices_decode(wire,size,&records)!=SKAC_OK)stored=ESP_FAIL;
        if(stored==ESP_OK) {
            state.keypad_count=records.count;
            for(size_t i=0;i<records.count;i++) {
                state.keypads[i].record=records.records[i];
                if(state.generation<records.records[i].generation)state.generation=records.records[i].generation;
            }
        }else if(stored!=ESP_ERR_NVS_NOT_FOUND)state.storage_error=true;
        skac_crypto_zero(&records,sizeof(records));skac_crypto_zero(wire,sizeof(wire));nvs_close(settings);
    }else if(stored!=ESP_ERR_NVS_NOT_FOUND)state.storage_error=true;
    // Pairing records are authoritative even before the first event after a reboot.
    for(size_t i=0;i<state.keypad_count;i++) {
        const touch_device_record_t *record=&state.keypads[i].record;
        if(access_manager_reconcile_keypad(record->mac,record->generation,record->name)!=ESP_OK) {
            state.storage_error=true;
            return ESP_ERR_INVALID_STATE;
        }
    }
    return start_ble();
}
esp_err_t touch_manager_scan(void)
{
    if (!state.mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    ++state.scan_metrics.requests;
    if (!state.ready) ++state.scan_metrics.blocked_not_ready;
    else if (state.scanning) ++state.scan_metrics.blocked_scanning;
    else if (state.pairing) ++state.scan_metrics.blocked_pairing;
    else if (state.account_loading) ++state.scan_metrics.blocked_account_loading;
    else if (connected_count()) ++state.scan_metrics.blocked_connected;
    else goto start_scan;
    xSemaphoreGive(state.mutex); return ESP_ERR_INVALID_STATE;
start_scan:
    state.nearby_count=0; state.scanning=true;
    state.scan_metrics.started_ms=now_ms();
    state.next_battery_scan_ms=state.scan_metrics.started_ms+300000;
    ++state.scan_metrics.started;
    xSemaphoreGive(state.mutex);
    const struct ble_gap_disc_params parameters={.passive=0,.filter_duplicates=0,.itvl=72,.window=48};
    const int result=ble_gap_disc(state.address_type,8000,&parameters,gap,NULL);
    if (result) {
        xSemaphoreTake(state.mutex,portMAX_DELAY);
        if(state.scanning) {
            state.scanning=false;
            ++state.scan_metrics.start_failures;
            state.scan_metrics.last_duration_ms=now_ms()-state.scan_metrics.started_ms;
            state.scan_metrics.last_stop_reason=result;
        }
        xSemaphoreGive(state.mutex);
    }
    return result ? ESP_FAIL : ESP_OK;
}
static void address_string(const ble_addr_t *address, char out[18])
{
    snprintf(out,18,"%02X:%02X:%02X:%02X:%02X:%02X",address->val[5],address->val[4],address->val[3],
             address->val[2],address->val[1],address->val[0]);
}
static esp_err_t save_devices(const touch_devices_t *records)
{
    uint8_t wire[TOUCH_DEVICES_WIRE_MAX]={0};size_t length=0;
    if(touch_devices_encode(records,wire,sizeof(wire),&length)!=SKAC_OK)return ESP_ERR_INVALID_ARG;
    nvs_handle_t settings;esp_err_t result=nvs_open("touch",NVS_READWRITE,&settings);
    if(result==ESP_OK) {
        result=nvs_set_blob(settings,"keypads",wire,length);
        if(result==ESP_OK)result=nvs_set_u32(settings,"generation",state.generation);
        // The saved table supersedes a pairing candidate.
        if(result==ESP_OK) {
            const esp_err_t erased=nvs_erase_key(settings,"candidate");
            if(erased!=ESP_OK && erased!=ESP_ERR_NVS_NOT_FOUND)result=erased;
        }
        if(result==ESP_OK)result=nvs_commit(settings);
        nvs_close(settings);
    }
    skac_crypto_zero(wire,sizeof(wire));return result;
}
// noinline: keep these record/wire buffers off pair_worker's frame during TLS.
static __attribute__((noinline)) esp_err_t save_candidate(const pair_request_t *request,const uint8_t key[16],uint32_t generation)
{
    touch_devices_t candidate={.count=1};touch_device_record_t *record=&candidate.records[0];
    record->address_type=request->target.type;memcpy(record->mac,request->target.val,6);memcpy(record->key,key,16);
    record->generation=generation;record->battery=-1;snprintf(record->name,sizeof(record->name),"%s",request->name);
    uint8_t wire[TOUCH_DEVICES_WIRE_MAX]={0};size_t length=0;
    esp_err_t result=touch_devices_encode(&candidate,wire,sizeof(wire),&length)==SKAC_OK ? ESP_OK : ESP_FAIL;
    nvs_handle_t settings;
    if(result==ESP_OK && (result=nvs_open("touch",NVS_READWRITE,&settings))==ESP_OK) {
        result=nvs_set_blob(settings,"candidate",wire,length);
        if(result==ESP_OK)result=nvs_set_u32(settings,"generation",generation);
        if(result==ESP_OK)result=nvs_commit(settings);
        nvs_close(settings);
    }
    skac_crypto_zero(wire,sizeof(wire));skac_crypto_zero(&candidate,sizeof(candidate));return result;
}
static void pairing_status(const char *message)
{
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    snprintf(state.pair_status,sizeof(state.pair_status),"%s",message);
    xSemaphoreGive(state.mutex);
}
static void login_worker(void *argument)
{
    pair_request_t *request=argument;
    // account_loading gives this worker sole ownership of state.account and
    // state.devices. Readers use them only after account_ready/device_count.
    size_t count=0; const char *error=NULL;
    pairing_status("Connecting to SwitchBot…");
    esp_err_t result=touch_cloud_login(request->email,request->password,&state.account,&error);
    skac_crypto_zero(request,sizeof(*request)); free(request);
    if (result==ESP_OK) {
        pairing_status("Loading your devices…");
        result=touch_cloud_devices(&state.account,state.devices,&count,&error);
    }
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if (result==ESP_OK) {
        state.device_count=count; state.account_ready=true; state.account_expiry=now_ms()+600000;
    } else {
        skac_crypto_zero(&state.account,sizeof(state.account)); skac_crypto_zero(state.devices,sizeof(state.devices));
    }
    state.account_loading=false;
    xSemaphoreGive(state.mutex);
    ESP_LOGI("touch","login worker stack high-water: %u B unused of 6144",(unsigned)uxTaskGetStackHighWaterMark(NULL));
    pairing_status(error ? error : "Account connected. Looking for your nearby keypad…");
    if (result==ESP_OK) touch_manager_scan();
    skac_resources_task_exit();
    vTaskDelete(NULL);
}
esp_err_t touch_manager_login(const char *email, const char *password)
{
    if (!state.mutex || !email || !password || !email[0] || !password[0] || strlen(email)>128 || strlen(password)>128)
        return ESP_ERR_INVALID_ARG;
    char ip[16]; if (!wifi_get_sta_ip(ip,sizeof(ip))) return ESP_ERR_INVALID_STATE;
    pair_request_t *request=calloc(1,sizeof(*request)); if (!request) return ESP_ERR_NO_MEM;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if (!state.ready || state.pairing || state.account_loading || state.scanning) {
        xSemaphoreGive(state.mutex); free(request); return ESP_ERR_INVALID_STATE;
    }
    state.account_loading=true; state.account_ready=false; state.device_count=0;
    skac_crypto_zero(&state.account,sizeof(state.account));
    xSemaphoreGive(state.mutex);
    snprintf(request->email,sizeof(request->email),"%s",email); snprintf(request->password,sizeof(request->password),"%s",password);
    if (xTaskCreate(login_worker,"touch-login",6144,request,4,NULL)!=pdPASS) {
        xSemaphoreTake(state.mutex,portMAX_DELAY); state.account_loading=false; xSemaphoreGive(state.mutex);
        skac_crypto_zero(request,sizeof(*request)); free(request); return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
esp_err_t touch_manager_logout(void)
{
    if (!state.mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if (state.pairing || state.account_loading) { xSemaphoreGive(state.mutex); return ESP_ERR_INVALID_STATE; }
    state.account_ready=false; state.device_count=0; skac_crypto_zero(&state.account,sizeof(state.account));
    xSemaphoreGive(state.mutex); return ESP_OK;
}
static void pair_progress(unsigned step, const char *message)
{
    xSemaphoreTake(state.mutex,portMAX_DELAY); state.pair_step=step; xSemaphoreGive(state.mutex);
    pairing_status(message);
}
static __attribute__((noinline)) esp_err_t commit_association(const pair_request_t *request,const uint8_t shared[16],
                                                                uint32_t generation,const char **error_out)
{
    const char *error="Keypad writes completed but local save failed; retry association before use";
    esp_err_t result;
    touch_devices_t updated={0};
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    updated.count=state.keypad_count;
    for(size_t i=0;i<updated.count;i++)updated.records[i]=state.keypads[i].record;
    xSemaphoreGive(state.mutex);
    if(request->slot==updated.count)++updated.count;
    touch_device_record_t *record=&updated.records[request->slot];
    record->address_type=request->target.type;memcpy(record->mac,request->target.val,6);memcpy(record->key,shared,16);
    record->generation=generation;snprintf(record->name,sizeof(record->name),"%s",request->name);record->battery=-1;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    for(size_t i=0;i<state.nearby_count;i++)if(!memcmp(state.nearby[i].address.val,record->mac,6))record->battery=state.nearby[i].battery;
    xSemaphoreGive(state.mutex);
    result=save_devices(&updated);
    if(result==ESP_OK) {
        // Keep the new durable key even if access settings require recovery.
        result=access_manager_reconcile_keypad(record->mac,record->generation,record->name);
        error="Association saved; access settings could not be synchronized";
        xSemaphoreTake(state.mutex,portMAX_DELAY);
        skac_crypto_zero(&state.keypads[request->slot],sizeof(keypad_t));state.keypads[request->slot].record=*record;
        if(record->battery>=0)state.keypads[request->slot].battery_seen_ms=now_ms();
        state.keypad_count=updated.count;state.storage_error=result!=ESP_OK;skac_console_emit(SKAC_DIAG_KEYPAD_ASSOCIATED,now_ms());
        xSemaphoreGive(state.mutex);
    }
    skac_crypto_zero(&updated,sizeof(updated));
    *error_out=error;
    return result;
}
#define PAIR_STACK_BYTES 6144u
static void pair_worker(void *argument)
{
    pair_request_t *request=argument;
    uint8_t communication[16]={0}, shared[16]={0}, slot=0, lock_mac[6];
    const char *error="Association could not start";
    pairing_status("Preparing the selected keypad");
    // state.pairing excludes every state.account writer (login, logout,
    // expiry), so read it in place: a 1.5 KiB copy would sit on this stack
    // throughout the key-fetch TLS session.
    esp_err_t result=touch_cloud_fetch_key(&state.account,request->target.val,communication,&slot,&error);
    ESP_LOGI("touch","pair worker stack after key fetch: %u B unused of %u",(unsigned)uxTaskGetStackHighWaterMark(NULL),(unsigned)PAIR_STACK_BYTES);
    if (result!=ESP_OK) goto done;
    esp_fill_random(shared,sizeof(shared));
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    const uint32_t generation=state.generation==UINT32_MAX ? 0 : state.generation+1;
    xSemaphoreGive(state.mutex);
    // Preflight persistent candidate BEFORE touching the physical keypad. A
    // candidate is never activated on boot. Interrupted pairing requires retry.
    error="Storage unavailable; keypad has not been modified";
    if (!generation || save_candidate(request,shared,generation)!=ESP_OK ||
        esp_read_mac(lock_mac,ESP_MAC_BT)!=ESP_OK) { result=ESP_FAIL; goto done; }
    xSemaphoreTake(state.mutex,portMAX_DELAY);state.generation=generation;xSemaphoreGive(state.mutex);
    pairing_status("Configuring selected Touch over BLE; keep it awake and nearby");
    // Keep existing keypad advertising/links available while provisioning another.
    advertise();
    result=touch_pair_run(state.address_type,&request->target,communication,slot,shared,lock_mac,&error,pair_progress);
    if (result!=ESP_OK) goto done;
    result=commit_association(request,shared,generation,&error);
    if (result!=ESP_OK) goto done;
    error=NULL;
done:
    skac_crypto_zero(communication,sizeof(communication)); skac_crypto_zero(shared,sizeof(shared));
    skac_crypto_zero(request,sizeof(*request)); free(request);
    pairing_status(error ? error : "Configuration sent. Present an existing credential to verify real events.");
    xSemaphoreTake(state.mutex,portMAX_DELAY); state.pairing=false; state.pair_failed=error!=NULL; xSemaphoreGive(state.mutex);
    advertise();
    ESP_LOGI("touch","pair worker stack high-water: %u B unused of %u",(unsigned)uxTaskGetStackHighWaterMark(NULL),(unsigned)PAIR_STACK_BYTES);
    skac_resources_task_exit();
    vTaskDelete(NULL);
}
esp_err_t touch_manager_pair(const char *address)
{
    if (!state.mutex || !address || strlen(address)!=17) return ESP_ERR_INVALID_ARG;
    char ip[16]; if (!wifi_get_sta_ip(ip,sizeof(ip))) return ESP_ERR_INVALID_STATE;
    pair_request_t *request=calloc(1,sizeof(*request)); if (!request) return ESP_ERR_NO_MEM;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    bool found=false;
    for (size_t i=0;i<state.nearby_count;i++) {
        char candidate[18]; address_string(&state.nearby[i].address,candidate);
        if (!strcmp(candidate,address)) {
            for (size_t j=0;j<state.device_count;j++) if (!memcmp(state.devices[j].mac,state.nearby[i].address.val,6)) {
                request->target=state.nearby[i].address;
                snprintf(request->name,sizeof(request->name),"%s",state.devices[j].name); found=true; break;
            }
            break;
        }
    }
    request->slot=state.keypad_count;
    for(size_t i=0;i<state.keypad_count;i++)if(!memcmp(state.keypads[i].record.mac,request->target.val,6)){request->slot=i;break;}
    const bool target_connected=request->slot<state.keypad_count && state.keypads[request->slot].connected;
    if(!found || !state.ready || !state.account_ready || now_ms()>=state.account_expiry || state.account_loading ||
       state.pairing || state.removing || state.storage_error || state.scanning || target_connected || request->slot>=TOUCH_KEYPADS_MAX ||
       connected_count()>=CONFIG_BT_NIMBLE_MAX_CONNECTIONS) {
        xSemaphoreGive(state.mutex);free(request);return ESP_ERR_INVALID_STATE;
    }
    state.pairing=true;state.pair_slot=request->slot;memcpy(state.pair_mac,request->target.val,6); state.pair_step=0; state.event_seen=false; state.pair_failed=false; state.pair_status[0]=0;
    xSemaphoreGive(state.mutex);
    if (xTaskCreate(pair_worker,"touch-pair",PAIR_STACK_BYTES,request,4,NULL)!=pdPASS) {
        xSemaphoreTake(state.mutex,portMAX_DELAY); state.pairing=false; xSemaphoreGive(state.mutex);
        skac_crypto_zero(request,sizeof(*request)); free(request); return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
esp_err_t touch_manager_remove(const char *address,uint32_t generation)
{
    if(!state.mutex || !address || strlen(address)!=17 || !generation)return ESP_ERR_INVALID_ARG;
    touch_devices_t records={0};size_t slot;uint16_t connection=BLE_HS_CONN_HANDLE_NONE;
    uint8_t mac[6]={0};
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if(state.pairing || state.removing || state.account_loading) {
        xSemaphoreGive(state.mutex);return ESP_ERR_INVALID_STATE;
    }
    for(slot=0;slot<state.keypad_count;slot++) {
        ble_addr_t peer={.type=state.keypads[slot].record.address_type};
        memcpy(peer.val,state.keypads[slot].record.mac,6);
        char text[18];address_string(&peer,text);
        if(!strcmp(address,text))break;
    }
    if(slot==state.keypad_count || state.keypads[slot].record.generation!=generation) {
        xSemaphoreGive(state.mutex);return ESP_ERR_INVALID_STATE;
    }
    state.removing=true;state.keypads[slot].removing=true;
    memcpy(mac,state.keypads[slot].record.mac,6);
    for(size_t i=0;i<state.keypad_count;i++)if(i!=slot)records.records[records.count++]=state.keypads[i].record;
    xSemaphoreGive(state.mutex);
    // Revoke and persist mappings before dropping the key. A partial failure
    // keeps the association visible for retry, with no old grants resurrected.
    esp_err_t result=access_manager_forget_keypad(mac);
    if(result==ESP_OK)result=save_devices(&records);
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if(result==ESP_OK) {
        if(state.keypads[slot].connected)connection=state.keypads[slot].connection;
        skac_touch_clear(&state.keypads[slot].session);
        memmove(&state.keypads[slot],&state.keypads[slot+1],
            (state.keypad_count-slot-1)*sizeof(keypad_t));
        skac_crypto_zero(&state.keypads[--state.keypad_count],sizeof(keypad_t));
        for(size_t i=0;i<state.event_count;) {
            if(!memcmp(state.events[i].mac,mac,6)) {
                memmove(&state.events[i],&state.events[i+1],(--state.event_count-i)*sizeof(event_t));
                memset(&state.events[state.event_count],0,sizeof(event_t));
            } else ++i;
        }
        if(!memcmp(state.pair_mac,mac,6)) {
            memset(state.pair_mac,0,6);state.event_seen=false;state.pair_status[0]=0;state.pair_failed=false;
        }
    } else state.keypads[slot].removing=false;
    state.removing=false;xSemaphoreGive(state.mutex);
    skac_crypto_zero(&records,sizeof(records));skac_crypto_zero(mac,sizeof(mac));
    if(connection!=BLE_HS_CONN_HANDLE_NONE)ble_gap_terminate(connection,BLE_ERR_REM_USER_CONN_TERM);
    if(result==ESP_OK)advertise();
    return result;
}
cJSON *touch_manager_export_backup(void)
{
    struct {
        ble_addr_t address;
        uint32_t generation;
        char name[TOUCH_NAME_SIZE];
    } snapshot[TOUCH_KEYPADS_MAX];
    size_t count = 0;
    if (state.mutex) {
        xSemaphoreTake(state.mutex, portMAX_DELAY);
        count = state.keypad_count;
        if (count > TOUCH_KEYPADS_MAX)
            count = TOUCH_KEYPADS_MAX;
        for (size_t i = 0; i < count; ++i) {
            const touch_device_record_t *record = &state.keypads[i].record;
            snapshot[i].address.type = 0;
            memcpy(snapshot[i].address.val, record->mac, sizeof(record->mac));
            snapshot[i].generation = record->generation;
            memcpy(snapshot[i].name, record->name, sizeof(snapshot[i].name));
            snapshot[i].name[sizeof(snapshot[i].name) - 1] = '\0';
        }
        xSemaphoreGive(state.mutex);
    }

    cJSON *root = cJSON_CreateObject();
    if (!root)
        return NULL;
    if (!cJSON_AddBoolToObject(root, "paired", count != 0) ||
        !cJSON_AddStringToObject(root, "paired_name", count ? snapshot[0].name : "Keypad Touch"))
        goto failed;
    cJSON *items = cJSON_AddArrayToObject(root, "keypads");
    if (!items)
        goto failed;
    for (size_t i = 0; i < count; ++i) {
        char address[18];
        address_string(&snapshot[i].address, address);
        cJSON *item = cJSON_CreateObject();
        if (!item || !cJSON_AddItemToArray(items, item)) {
            cJSON_Delete(item);
            goto failed;
        }
        if (!cJSON_AddStringToObject(item, "id", address) ||
            !cJSON_AddStringToObject(item, "address", address) ||
            !cJSON_AddStringToObject(item, "name", snapshot[i].name) ||
            !cJSON_AddStringToObject(item, "model", "SwitchBot Keypad Touch") ||
            !cJSON_AddNumberToObject(item, "generation", snapshot[i].generation))
            goto failed;
    }
    return root;

failed:
    cJSON_Delete(root);
    return NULL;
}

cJSON *touch_manager_export(void)
{
    cJSON *root=cJSON_CreateObject();if(!root)return NULL;
    if(!state.mutex){cJSON_AddBoolToObject(root,"ready",false);return root;}
    nearby_t nearby[NEARBY_MAX];event_t events[EVENTS_MAX];size_t nearby_count,event_count;
    char nearby_names[NEARBY_MAX][sizeof(state.devices[0].name)] = {{0}};
    keypad_export_t keypads[TOUCH_KEYPADS_MAX];size_t keypad_count;
    scan_metrics_t scan_metrics;
    bool ready,scanning,connected,account_ready,account_loading,event_seen,pair_failed,pairing,storage_error;
    unsigned pair_step;uint32_t rejected,generation;char pair_status[sizeof(state.pair_status)];
    char paired_name[TOUCH_NAME_SIZE];size_t copy_count;
    uint64_t snapshot_ms;
    cJSON *keypad_array=cJSON_AddArrayToObject(root,"keypads");
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    snapshot_ms=now_ms();ready=state.ready;scanning=state.scanning;connected=connected_count()>0;
    account_ready=state.account_ready;account_loading=state.account_loading;event_seen=state.event_seen;
    pair_failed=state.pair_failed;pairing=state.pairing;storage_error=state.storage_error;
    pair_step=state.pair_step;rejected=state.rejected;keypad_count=state.keypad_count;
    copy_count=keypad_count;
    if(copy_count>TOUCH_KEYPADS_MAX)copy_count=TOUCH_KEYPADS_MAX;
    for(size_t i=0;i<copy_count;i++) {
        const keypad_t *source=&state.keypads[i];keypad_export_t *target=&keypads[i];
        memcpy(target->mac,source->record.mac,sizeof(target->mac));
        target->generation=source->record.generation;target->rejected=source->rejected;
        target->battery_seen_ms=source->battery_seen_ms;target->battery=source->record.battery;
        target->connected=source->connected;target->event_seen=source->event_seen;target->scan_rssi=source->scan_rssi;
        snprintf(target->name,sizeof(target->name),"%s",source->record.name);
    }
    snprintf(paired_name,sizeof(paired_name),"%s",keypad_count ? state.keypads[0].record.name : "Keypad Touch");
    generation=keypad_count ? state.keypads[0].record.generation : 0;
    snprintf(pair_status,sizeof(pair_status),"%s",state.pair_status);
    scan_metrics=state.scan_metrics;
    nearby_count=state.nearby_count;event_count=state.event_count;
    if(nearby_count>NEARBY_MAX)nearby_count=NEARBY_MAX;
    if(event_count>EVENTS_MAX)event_count=EVENTS_MAX;
    memcpy(nearby,state.nearby,nearby_count*sizeof(*nearby));
    memcpy(events,state.events,event_count*sizeof(*events));
    for(size_t i=0;i<nearby_count;i++) {
        for(size_t j=0;j<state.device_count;j++) {
            if(memcmp(state.devices[j].mac,nearby[i].address.val,6))continue;
            memcpy(nearby_names[i],state.devices[j].name,sizeof(nearby_names[i]));
            break;
        }
    }
    xSemaphoreGive(state.mutex);

    cJSON *scan=cJSON_AddObjectToObject(root,"ble_scan");
    cJSON_AddBoolToObject(root,"ready",ready);cJSON_AddBoolToObject(root,"paired",keypad_count>0);
    cJSON_AddBoolToObject(root,"scanning",scanning);cJSON_AddBoolToObject(root,"connected",connected);
    if(scan) {
        cJSON_AddNumberToObject(scan,"requests",scan_metrics.requests);
        cJSON_AddNumberToObject(scan,"started",scan_metrics.started);
        cJSON_AddNumberToObject(scan,"completed",scan_metrics.completed);
        cJSON_AddNumberToObject(scan,"stop_failures",scan_metrics.stop_failures);
        cJSON_AddNumberToObject(scan,"start_failures",scan_metrics.start_failures);
        cJSON_AddNumberToObject(scan,"reset_aborts",scan_metrics.reset_aborts);
        cJSON_AddNumberToObject(scan,"candidate_reports",scan_metrics.candidate_reports);
        cJSON_AddNumberToObject(scan,"nearby_overflow_reports",scan_metrics.nearby_overflow_reports);
        cJSON_AddNumberToObject(scan,"last_duration_ms",(double)scan_metrics.last_duration_ms);
        cJSON_AddNumberToObject(scan,"last_stop_reason",scan_metrics.last_stop_reason);
        cJSON_AddNumberToObject(scan,"blocked_not_ready",scan_metrics.blocked_not_ready);
        cJSON_AddNumberToObject(scan,"blocked_scanning",scan_metrics.blocked_scanning);
        cJSON_AddNumberToObject(scan,"blocked_pairing",scan_metrics.blocked_pairing);
        cJSON_AddNumberToObject(scan,"blocked_account_loading",scan_metrics.blocked_account_loading);
        cJSON_AddNumberToObject(scan,"blocked_connected",scan_metrics.blocked_connected);
        if(scanning)cJSON_AddNumberToObject(scan,"active_duration_ms",(double)(snapshot_ms-scan_metrics.started_ms));
    }
    cJSON_AddBoolToObject(root,"account_ready",account_ready);cJSON_AddBoolToObject(root,"account_loading",account_loading);
    cJSON_AddStringToObject(root,"paired_name",paired_name);
    char first_address[18]={0};
    for(size_t i=0;i<copy_count;i++) {
        keypad_export_t *keypad=&keypads[i];ble_addr_t address={0};memcpy(address.val,keypad->mac,6);
        char text[18];address_string(&address,text);if(!i)snprintf(first_address,sizeof(first_address),"%s",text);
        cJSON *item=cJSON_CreateObject();cJSON_AddItemToArray(keypad_array,item);
        cJSON_AddStringToObject(item,"id",text);cJSON_AddStringToObject(item,"address",text);cJSON_AddStringToObject(item,"name",keypad->name);
        cJSON_AddStringToObject(item,"model","SwitchBot Keypad Touch");cJSON_AddBoolToObject(item,"connected",keypad->connected);
        cJSON_AddNumberToObject(item,"generation",keypad->generation);cJSON_AddNumberToObject(item,"battery",keypad->battery);
        cJSON_AddBoolToObject(item,"event_seen",keypad->event_seen);cJSON_AddBoolToObject(item,"suspended",access_manager_keypad_suspended(keypad->mac));cJSON_AddNumberToObject(item,"rejected",keypad->rejected);
        if(keypad->battery_seen_ms)cJSON_AddNumberToObject(item,"battery_age_ms",(double)(snapshot_ms-keypad->battery_seen_ms));
        else cJSON_AddNullToObject(item,"battery_age_ms");
        if(keypad->scan_rssi)cJSON_AddNumberToObject(item,"scan_rssi",keypad->scan_rssi);
    }
    cJSON_AddStringToObject(root,"paired_address",first_address);
    cJSON_AddNumberToObject(root,"generation",generation);
    cJSON_AddNumberToObject(root,"keypad_capacity",TOUCH_KEYPADS_MAX);cJSON_AddNumberToObject(root,"connection_capacity",CONFIG_BT_NIMBLE_MAX_CONNECTIONS);
    cJSON_AddNumberToObject(root,"pair_step",pair_step);cJSON_AddBoolToObject(root,"event_seen",event_seen);
    cJSON_AddBoolToObject(root,"pair_failed",pair_failed);cJSON_AddBoolToObject(root,"pairing",pairing);
    cJSON_AddStringToObject(root,"pair_status",pair_status);cJSON_AddBoolToObject(root,"storage_error",storage_error);
    cJSON_AddNumberToObject(root,"rejected",rejected);
    cJSON *devices=cJSON_AddArrayToObject(root,"nearby"),*history=cJSON_AddArrayToObject(root,"events");
    for(size_t i=0;i<nearby_count;i++)if(nearby_names[i][0]) {
        char address[18];address_string(&nearby[i].address,address);
        cJSON *item=cJSON_CreateObject();cJSON_AddItemToArray(devices,item);cJSON_AddStringToObject(item,"id",address);
        cJSON_AddStringToObject(item,"address",address);cJSON_AddStringToObject(item,"name",nearby_names[i]);
        cJSON_AddStringToObject(item,"model","SwitchBot Keypad family");cJSON_AddNumberToObject(item,"rssi",nearby[i].rssi);
        cJSON_AddNumberToObject(item,"battery",nearby[i].battery);
    }
    static const char *methods[]={"unknown","PIN","NFC","Fingerprint","Lock"};
    for(size_t i=0;i<event_count;i++) {
        cJSON *item=cJSON_CreateObject();cJSON_AddItemToArray(history,item);
        ble_addr_t address={0};memcpy(address.val,events[i].mac,6);char text[18];address_string(&address,text);
        cJSON_AddNumberToObject(item,"id",events[i].sequence);cJSON_AddNumberToObject(item,"uptime_ms",(double)events[i].uptime);
        cJSON_AddStringToObject(item,"keypad_id",text);cJSON_AddStringToObject(item,"keypad_name",events[i].name);
        cJSON_AddNumberToObject(item,"pairing_generation",events[i].generation);
        cJSON_AddStringToObject(item,"method",methods[events[i].event.method]);cJSON_AddNumberToObject(item,"reference",events[i].event.reference);
        cJSON_AddStringToObject(item,"verification","native-16-bit-prefix");
        if(events[i].rssi)cJSON_AddNumberToObject(item,"rssi",events[i].rssi);
        cJSON_AddNumberToObject(item,"connects",events[i].connects);cJSON_AddNumberToObject(item,"link_ms",events[i].link_ms);
    }
    return root;
}

cJSON *touch_manager_export_progress(void)
{
    if (!state.mutex) return touch_manager_export();

    char status[sizeof(state.pair_status)];
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    const bool loading=state.account_loading, pairing=state.pairing;
    const unsigned step=state.pair_step;
    if (loading || pairing) memcpy(status,state.pair_status,sizeof(status));
    xSemaphoreGive(state.mutex);
    if (!loading && !pairing) return touch_manager_export();

    cJSON *root=cJSON_CreateObject();
    if (!root || !cJSON_AddBoolToObject(root,"progress_only",true) ||
        !cJSON_AddBoolToObject(root,"account_loading",loading) ||
        !cJSON_AddBoolToObject(root,"pairing",pairing) ||
        !cJSON_AddNumberToObject(root,"pair_step",step) ||
        !cJSON_AddStringToObject(root,"pair_status",status)) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

bool touch_manager_healthy(void)
{
    if(!state.mutex)return false;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    // An eligible but failed advertisement leaves paired keypads unreachable.
    const bool healthy=state.ready&&!state.storage_error&&!state.advertise_failed;
    xSemaphoreGive(state.mutex);return healthy;
}

bool touch_manager_setup_busy(void)
{
    if(!state.mutex)return false;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    const bool busy=state.account_loading||state.pairing;
    xSemaphoreGive(state.mutex);
    return busy;
}
