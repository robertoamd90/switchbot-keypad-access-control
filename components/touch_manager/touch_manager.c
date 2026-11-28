// SPDX-License-Identifier: GPL-3.0-only
// Independently authored native IDF transport. Wire facts: PROTOCOL_RESEARCH.md.
#include "touch_manager.h"
#include "skac_touch.h"
#include "touch_pair.h"
#include "touch_cloud.h"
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
typedef struct { uint32_t sequence; uint64_t uptime; skac_touch_event_t event; } event_t;
static struct {
    SemaphoreHandle_t mutex;
    bool ready, scanning, paired, connected, subscribed, storage_error;
    bool pairing, account_loading, account_ready;
    touch_cloud_session_t account;
    touch_cloud_device_t devices[TOUCH_ACCOUNT_DEVICES_MAX];
    size_t device_count;
    uint64_t account_expiry;
    char paired_name[64];
    char pair_status[160];
    uint32_t generation;
    unsigned pair_step;
    bool event_seen, pair_failed;
    uint8_t address_type;
    uint16_t connection, notify_handle;
    ble_addr_t keypad;
    uint8_t key[16];
    nearby_t nearby[NEARBY_MAX];
    size_t nearby_count, event_count;
    event_t events[EVENTS_MAX];
    uint32_t sequence, rejected;
    skac_touch_session_t session;
} state;
typedef struct { ble_addr_t target; char email[129], password[129], name[64]; } pair_request_t;

static const ble_uuid128_t service_uuid=BLE_UUID128_INIT(
    0x1b,0xc5,0xd5,0xa5,0x02,0x00,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0x00,0x0d,0xa2,0xcb);
static const ble_uuid128_t rx_uuid=BLE_UUID128_INIT(
    0x1b,0xc5,0xd5,0xa5,0x02,0x00,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0x02,0x00,0xa2,0xcb);
static const ble_uuid128_t tx_uuid=BLE_UUID128_INIT(
    0x1b,0xc5,0xd5,0xa5,0x02,0x00,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0x03,0x00,0xa2,0xcb);
static int gap(struct ble_gap_event *event, void *arg);
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time()/1000; }
static void expire_connection(void *argument)
{
    (void)argument;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    const bool expired=state.connected && now_ms()>=state.session.deadline_ms;
    const uint16_t connection=state.connection;
    if (state.account_ready && now_ms()>=state.account_expiry && !state.pairing && !state.account_loading) {
        state.account_ready=false; state.device_count=0; skac_crypto_zero(&state.account,sizeof(state.account));
    }
    xSemaphoreGive(state.mutex);
    if (expired) ble_gap_terminate(connection,BLE_ERR_REM_USER_CONN_TERM);
}
static void advertise(void)
{
    if (!state.ready || !state.paired || state.connected || state.pairing) return;
    struct ble_hs_adv_fields fields={0};
    static const uint8_t manufacturer[]={0x27,0x09,0,0x10,0xa5,0xb8,0,0,0};
    fields.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128=&service_uuid; fields.num_uuids128=1; fields.uuids128_is_complete=1;
    // The UUID and manufacturer data exceed one 31-byte PDU together.
    if (ble_gap_adv_set_fields(&fields)) return;
    memset(&fields,0,sizeof(fields)); fields.mfg_data=manufacturer; fields.mfg_data_len=sizeof(manufacturer);
    if (ble_gap_adv_rsp_set_fields(&fields)) return;
    struct ble_gap_adv_params parameters={.conn_mode=BLE_GAP_CONN_MODE_UND,.disc_mode=BLE_GAP_DISC_MODE_GEN};
    if (ble_gap_adv_start(state.address_type,NULL,BLE_HS_FOREVER,&parameters,gap,NULL))
        ESP_LOGW("touch","Advertising unavailable");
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
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    const skac_result_t result=state.paired && state.connected && state.subscribed && connection==state.connection ?
        skac_touch_receive(&state.session,frame,length,now_ms(),&reply) : SKAC_DENIED;
    if (result!=SKAC_OK) {
        ++state.rejected;
        xSemaphoreGive(state.mutex); skac_crypto_zero(frame,sizeof(frame));
        ble_gap_terminate(connection,BLE_ERR_REM_USER_CONN_TERM);
        return BLE_ATT_ERR_UNLIKELY;
    }
    struct os_mbuf *message=ble_hs_mbuf_from_flat(reply.bytes,(uint16_t)reply.length);
    const int sent=message ? ble_gatts_notify_custom(connection,state.notify_handle,message) : BLE_HS_ENOMEM;
    if (reply.recognized) {
        state.event_seen=true;
        event_t item={.sequence=++state.sequence,.uptime=now_ms(),.event=reply.event};
        if (state.event_count==EVENTS_MAX) {
            memmove(state.events,state.events+1,(EVENTS_MAX-1)*sizeof(event_t)); --state.event_count;
        }
        // Record the verified incoming event even if notification allocation or
        // delivery fails; the retry cache suppresses a second event.
        state.events[state.event_count++]=item; // Diagnostic only: no access provider.
    }
    xSemaphoreGive(state.mutex);
    skac_crypto_zero(frame,sizeof(frame)); skac_crypto_zero(&reply,sizeof(reply));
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
    // 0x79 is shared by Keypad/Touch: UI still requires explicit model confirmation.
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
    size_t index;
    for (index=0;index<state.nearby_count;index++)
        if (!memcmp(&state.nearby[index].address,&discovery->addr,sizeof(ble_addr_t))) break;
    if (index<NEARBY_MAX) {
        state.nearby[index]=(nearby_t){.address=discovery->addr,.rssi=discovery->rssi,.battery=battery};
        if (index==state.nearby_count) ++state.nearby_count;
    }
    xSemaphoreGive(state.mutex);
}
static int gap(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_DISC: discovered(&event->disc); break;
        case BLE_GAP_EVENT_DISC_COMPLETE:
            xSemaphoreTake(state.mutex,portMAX_DELAY); state.scanning=false; xSemaphoreGive(state.mutex); break;
        case BLE_GAP_EVENT_CONNECT:
            if (!event->connect.status) {
                struct ble_gap_conn_desc descriptor;
                if (ble_gap_conn_find(event->connect.conn_handle,&descriptor) || !state.paired ||
                    memcmp(descriptor.peer_id_addr.val,state.keypad.val,6)) {
                    ble_gap_terminate(event->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM); break;
                }
                uint8_t nonce[12]; esp_fill_random(nonce,sizeof(nonce));
                xSemaphoreTake(state.mutex,portMAX_DELAY);
                state.connection=event->connect.conn_handle; state.connected=true; state.subscribed=false;
                skac_touch_begin(&state.session,state.key,nonce,now_ms());
                xSemaphoreGive(state.mutex); skac_crypto_zero(nonce,sizeof(nonce));
            } else advertise();
            break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            xSemaphoreTake(state.mutex,portMAX_DELAY);
            if (state.connected && event->subscribe.conn_handle==state.connection &&
                event->subscribe.attr_handle==state.notify_handle) state.subscribed=event->subscribe.cur_notify;
            xSemaphoreGive(state.mutex); break;
        case BLE_GAP_EVENT_DISCONNECT:
            xSemaphoreTake(state.mutex,portMAX_DELAY);
            state.connected=false; state.subscribed=false; skac_touch_clear(&state.session);
            xSemaphoreGive(state.mutex); advertise(); break;
        default: break;
    }
    return 0;
}
static void synced(void)
{
    if (ble_hs_id_infer_auto(0,&state.address_type)) return;
    xSemaphoreTake(state.mutex,portMAX_DELAY); state.ready=true; xSemaphoreGive(state.mutex);
    advertise(); ESP_LOGI("touch","BLE ready; diagnostic outputs only");
}
static void reset(int reason)
{
    (void)reason;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    state.ready=false; state.scanning=false; state.connected=false; state.subscribed=false;
    skac_touch_clear(&state.session); xSemaphoreGive(state.mutex);
}
static void host(void *arg) { (void)arg; nimble_port_run(); nimble_port_freertos_deinit(); }
esp_err_t touch_manager_start(void)
{
    state.mutex=xSemaphoreCreateMutex(); if (!state.mutex) return ESP_ERR_NO_MEM;
    nvs_handle_t settings;
    esp_err_t stored=nvs_open("touch",NVS_READONLY,&settings);
    if (stored==ESP_OK) {
        uint8_t record[28]={0}; size_t size=sizeof(record);
        stored=nvs_get_blob(settings,"pair",record,&size);
        size_t name_size=sizeof(state.paired_name);
        if (nvs_get_str(settings,"name",state.paired_name,&name_size)!=ESP_OK)
            snprintf(state.paired_name,sizeof(state.paired_name),"Keypad Touch");
        nvs_close(settings);
        if (stored==ESP_OK && size==sizeof(record) && record[0]==1 && record[1]<=BLE_ADDR_RANDOM) {
            state.keypad.type=record[1]; memcpy(state.keypad.val,record+2,6); memcpy(state.key,record+8,16);
            for (unsigned i=0;i<4;i++) state.generation|=(uint32_t)record[24+i]<<(8*i);
            state.paired=state.generation!=0;
            if (!state.paired) state.storage_error=true;
        } else if (stored!=ESP_ERR_NVS_NOT_FOUND) state.storage_error=true;
        skac_crypto_zero(record,sizeof(record));
    } else if (stored!=ESP_ERR_NVS_NOT_FOUND) state.storage_error=true;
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
        return ESP_FAIL;
    nimble_port_freertos_init(host);
    static esp_timer_handle_t expiry_timer;
    const esp_timer_create_args_t timer_configuration={.callback=expire_connection,.name="touch-expiry"};
    result=esp_timer_create(&timer_configuration,&expiry_timer);
    if (result!=ESP_OK) return result;
    result=esp_timer_start_periodic(expiry_timer,1000000);
    if (result!=ESP_OK) return result;
    return ESP_OK;
}
esp_err_t touch_manager_scan(void)
{
    if (!state.mutex) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    if (!state.ready || state.scanning || state.connected || state.pairing) { xSemaphoreGive(state.mutex); return ESP_ERR_INVALID_STATE; }
    state.nearby_count=0; state.scanning=true;
    xSemaphoreGive(state.mutex);
    const struct ble_gap_disc_params parameters={.passive=0,.filter_duplicates=0,.itvl=160,.window=80};
    const int result=ble_gap_disc(state.address_type,5000,&parameters,gap,NULL);
    if (result) { xSemaphoreTake(state.mutex,portMAX_DELAY); state.scanning=false; xSemaphoreGive(state.mutex); }
    return result ? ESP_FAIL : ESP_OK;
}
static void address_string(const ble_addr_t *address, char out[18])
{
    snprintf(out,18,"%02X:%02X:%02X:%02X:%02X:%02X",address->val[5],address->val[4],address->val[3],
             address->val[2],address->val[1],address->val[0]);
}
static esp_err_t save_pair(const char *key_name, const pair_request_t *request, const uint8_t key[16], uint32_t generation)
{
    uint8_t record[28]={1,request->target.type};
    memcpy(record+2,request->target.val,6); memcpy(record+8,key,16);
    for (unsigned i=0;i<4;i++) record[24+i]=(uint8_t)(generation>>(8*i));
    nvs_handle_t settings;
    esp_err_t result=nvs_open("touch",NVS_READWRITE,&settings);
    if (result==ESP_OK) {
        result=nvs_set_blob(settings,key_name,record,sizeof(record));
        if (result==ESP_OK && !strcmp(key_name,"pair")) result=nvs_set_str(settings,"name",request->name);
        if (result==ESP_OK) result=nvs_commit(settings);
        nvs_close(settings);
    }
    skac_crypto_zero(record,sizeof(record)); return result;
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
    touch_cloud_session_t *session=calloc(1,sizeof(*session));
    touch_cloud_device_t *devices=calloc(TOUCH_ACCOUNT_DEVICES_MAX,sizeof(*devices));
    size_t count=0; const char *error="Not enough memory to connect the account";
    esp_err_t result=ESP_ERR_NO_MEM;
    pairing_status("Connecting to SwitchBot…");
    if (session && devices) result=touch_cloud_login(request->email,request->password,session,&error);
    skac_crypto_zero(request,sizeof(*request)); free(request);
    if (result==ESP_OK) {
        pairing_status("Loading your devices…");
        result=touch_cloud_devices(session,devices,&count,&error);
    }
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    state.account_loading=false;
    if (result==ESP_OK) {
        state.account=*session; memcpy(state.devices,devices,count*sizeof(*devices));
        state.device_count=count; state.account_ready=true; state.account_expiry=now_ms()+600000;
    }
    xSemaphoreGive(state.mutex);
    if (session) { skac_crypto_zero(session,sizeof(*session)); free(session); } free(devices);
    pairing_status(error ? error : "Account connected. Looking for your nearby keypad…");
    if (result==ESP_OK) touch_manager_scan();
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
    if (xTaskCreate(login_worker,"touch-login",10240,request,4,NULL)!=pdPASS) {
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
static void pair_worker(void *argument)
{
    pair_request_t *request=argument;
    uint8_t communication[16]={0}, shared[16]={0}, slot=0, lock_mac[6];
    const char *error="Association could not start";
    pairing_status("Preparing the selected keypad");
    touch_cloud_session_t account;
    xSemaphoreTake(state.mutex,portMAX_DELAY); account=state.account; xSemaphoreGive(state.mutex);
    esp_err_t result=touch_cloud_fetch_key(&account,request->target.val,communication,&slot,&error);
    skac_crypto_zero(&account,sizeof(account));
    if (result!=ESP_OK) goto done;
    esp_fill_random(shared,sizeof(shared));
    const uint32_t generation=state.generation+1;
    // Preflight persistent candidate BEFORE touching the physical keypad. A
    // candidate is never activated on boot. Interrupted pairing requires retry.
    error="Storage unavailable; keypad has not been modified";
    if (!generation || save_pair("candidate",request,shared,generation)!=ESP_OK ||
        esp_read_mac(lock_mac,ESP_MAC_BT)!=ESP_OK) { result=ESP_FAIL; goto done; }
    pairing_status("Configuring selected Touch over BLE; keep it awake and nearby");
    ble_gap_adv_stop();
    result=touch_pair_run(state.address_type,&request->target,communication,slot,shared,lock_mac,&error,pair_progress);
    if (result!=ESP_OK) goto done;
    error="Keypad writes completed but local save failed; retry association before use";
    result=save_pair("pair",request,shared,generation);
    if (result!=ESP_OK) goto done;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    state.keypad=request->target; memcpy(state.key,shared,16); state.generation=generation;
    state.paired=true; state.storage_error=false; state.event_count=0;
    snprintf(state.paired_name,sizeof(state.paired_name),"%s",request->name);
    skac_touch_clear(&state.session);
    xSemaphoreGive(state.mutex);
    error=NULL;
done:
    skac_crypto_zero(communication,sizeof(communication)); skac_crypto_zero(shared,sizeof(shared));
    skac_crypto_zero(request,sizeof(*request)); free(request);
    pairing_status(error ? error : "Configuration sent. Present an existing credential to verify real events.");
    xSemaphoreTake(state.mutex,portMAX_DELAY); state.pairing=false; state.pair_failed=error!=NULL; xSemaphoreGive(state.mutex);
    advertise();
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
    if (!found || !state.ready || !state.account_ready || now_ms()>=state.account_expiry ||
        state.account_loading || state.pairing || state.scanning || state.connected) {
        xSemaphoreGive(state.mutex); free(request); return ESP_ERR_INVALID_STATE;
    }
    state.pairing=true; state.pair_step=0; state.event_seen=false; state.pair_failed=false; state.pair_status[0]=0;
    xSemaphoreGive(state.mutex);
    if (xTaskCreate(pair_worker,"touch-pair",10240,request,4,NULL)!=pdPASS) {
        xSemaphoreTake(state.mutex,portMAX_DELAY); state.pairing=false; xSemaphoreGive(state.mutex);
        skac_crypto_zero(request,sizeof(*request)); free(request); return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
cJSON *touch_manager_export(void)
{
    cJSON *root=cJSON_CreateObject(); if (!root) return NULL;
    if (!state.mutex) { cJSON_AddBoolToObject(root,"ready",false); return root; }
    nearby_t nearby[NEARBY_MAX]; event_t events[EVENTS_MAX]; size_t nearby_count,event_count;
    xSemaphoreTake(state.mutex,portMAX_DELAY);
    cJSON_AddBoolToObject(root,"ready",state.ready); cJSON_AddBoolToObject(root,"paired",state.paired);
    cJSON_AddBoolToObject(root,"scanning",state.scanning); cJSON_AddBoolToObject(root,"connected",state.connected);
    if (state.account_ready && now_ms()>=state.account_expiry && !state.pairing) {
        state.account_ready=false; skac_crypto_zero(&state.account,sizeof(state.account)); state.device_count=0;
    }
    touch_cloud_device_t account_devices[TOUCH_ACCOUNT_DEVICES_MAX];
    const size_t account_count=state.device_count;
    memcpy(account_devices,state.devices,sizeof(account_devices));
    cJSON_AddBoolToObject(root,"account_ready",state.account_ready);
    cJSON_AddBoolToObject(root,"account_loading",state.account_loading);
    cJSON_AddStringToObject(root,"paired_name",state.paired_name[0] ? state.paired_name : "Keypad Touch");
    char paired_address[18]={0}; if (state.paired) address_string(&state.keypad,paired_address);
    cJSON_AddStringToObject(root,"paired_address",paired_address);
    cJSON_AddNumberToObject(root,"pair_step",state.pair_step);
    cJSON_AddBoolToObject(root,"event_seen",state.event_seen);
    cJSON_AddBoolToObject(root,"pair_failed",state.pair_failed);
    cJSON_AddBoolToObject(root,"pairing",state.pairing); cJSON_AddStringToObject(root,"pair_status",state.pair_status);
    cJSON_AddBoolToObject(root,"storage_error",state.storage_error); cJSON_AddNumberToObject(root,"generation",state.generation);
    cJSON_AddNumberToObject(root,"rejected",state.rejected);
    nearby_count=state.nearby_count; event_count=state.event_count;
    memcpy(nearby,state.nearby,sizeof(nearby)); memcpy(events,state.events,sizeof(events));
    xSemaphoreGive(state.mutex);
    cJSON *devices=cJSON_AddArrayToObject(root,"nearby"), *history=cJSON_AddArrayToObject(root,"events");
    for (size_t i=0;i<nearby_count;i++) {
        for (size_t j=0;j<account_count;j++) if (!memcmp(account_devices[j].mac,nearby[i].address.val,6)) {
            char address[18]; address_string(&nearby[i].address,address);
            cJSON *item=cJSON_CreateObject(); cJSON_AddItemToArray(devices,item);
            cJSON_AddStringToObject(item,"id",address); cJSON_AddStringToObject(item,"address",address); cJSON_AddStringToObject(item,"name",account_devices[j].name);
            cJSON_AddStringToObject(item,"model","SwitchBot Keypad family");
            cJSON_AddNumberToObject(item,"rssi",nearby[i].rssi); cJSON_AddNumberToObject(item,"battery",nearby[i].battery);
            break;
        }
    }
    static const char *methods[]={"unknown","PIN","NFC","Fingerprint","Lock"};
    for (size_t i=0;i<event_count;i++) {
        cJSON *item=cJSON_CreateObject(); cJSON_AddItemToArray(history,item);
        cJSON_AddNumberToObject(item,"id",events[i].sequence); cJSON_AddNumberToObject(item,"uptime_ms",(double)events[i].uptime);
        cJSON_AddStringToObject(item,"method",methods[events[i].event.method]);
        cJSON_AddNumberToObject(item,"reference",events[i].event.reference);
        cJSON_AddStringToObject(item,"verification","native-16-bit-prefix");
    }
    return root;
}
