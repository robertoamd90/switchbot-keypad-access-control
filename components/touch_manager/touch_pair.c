// SPDX-License-Identifier: GPL-3.0-only
// Independent synchronous worker over public native NimBLE/PSA APIs.
#include "touch_pair.h"
#include "skac_touch.h"
#include "skac_nfc_bench.h"
#include "skac_crypto.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "psa/crypto.h"
#include <string.h>
#include <stdatomic.h>
#include "esp_log.h"

static atomic_uint generation;
// Retain ownership of a handle whose termination was not yet acknowledged.
static atomic_uint pending_cleanup;
static bool central_available(void)
{
    const unsigned pending=atomic_load(&pending_cleanup);
    if(!pending)return true;
    struct ble_gap_conn_desc descriptor;
    if(!ble_gap_conn_find((uint16_t)(pending-1u),&descriptor))return false;
    atomic_store(&pending_cleanup,0);return true;
}
static void *job(void) { return (void *)(uintptr_t)atomic_load(&generation); }
static bool current(void *argument) { return (uintptr_t)argument==atomic_load(&generation); }
static struct {
    SemaphoreHandle_t complete, notification;
    uint16_t connection, first, last, rx, tx, cccd, tx_end;
    int result;
    uint8_t iv[16];
    uint8_t notification_message[20];
    uint16_t notification_length;
    uint32_t notification_sequence;
    bool have_iv, connected;
} link;
static portMUX_TYPE notification_mux=portMUX_INITIALIZER_UNLOCKED;
static bool scan_active, notification_armed, notification_received, notification_duplicate;
static const ble_uuid128_t service=BLE_UUID128_INIT(0x1b,0xc5,0xd5,0xa5,2,0,0xb8,0x9f,0xe6,0x11,0x4d,0x22,0,0x0d,0xa2,0xcb);
static const ble_uuid128_t rx=BLE_UUID128_INIT(0x1b,0xc5,0xd5,0xa5,2,0,0xb8,0x9f,0xe6,0x11,0x4d,0x22,2,0,0xa2,0xcb);
static const ble_uuid128_t tx=BLE_UUID128_INIT(0x1b,0xc5,0xd5,0xa5,2,0,0xb8,0x9f,0xe6,0x11,0x4d,0x22,3,0,0xa2,0xcb);
static void finish(int result) { link.result=result; xSemaphoreGive(link.complete); }
static bool wait_for(int immediate)
{
    if (immediate) return false;
    return xSemaphoreTake(link.complete,pdMS_TO_TICKS(10000))==pdTRUE && !link.result;
}
static void drain(void) { while (xSemaphoreTake(link.complete,0)==pdTRUE) {} }
static int gap(struct ble_gap_event *event, void *arg)
{
    if (!current(arg)) {
        // The controller may report a successful connection after timeout or
        // cancellation. Release that handle without touching a newer job.
        if (event->type == BLE_GAP_EVENT_CONNECT && !event->connect.status) {
            atomic_store(&pending_cleanup,(unsigned)event->connect.conn_handle+1u);
            ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        if(event->type==BLE_GAP_EVENT_DISCONNECT &&
           atomic_load(&pending_cleanup)==(unsigned)event->disconnect.conn.conn_handle+1u)
            atomic_store(&pending_cleanup,0);
        else if(event->type==BLE_GAP_EVENT_DISCONNECT && link.connected &&
                event->disconnect.conn.conn_handle==link.connection)
            link.connected=false;
        return 0;
    }
    if (event->type==BLE_GAP_EVENT_CONNECT) {
        link.connected=event->connect.status==0;
        link.connection=event->connect.conn_handle;
        finish(event->connect.status);
    } else if (event->type==BLE_GAP_EVENT_DISCONNECT) {
        link.connected=false; finish(BLE_HS_ENOTCONN); xSemaphoreGive(link.notification);
    } else if (event->type==BLE_GAP_EVENT_NOTIFY_RX && event->notify_rx.attr_handle==link.tx) {
        uint16_t length=0;
        uint8_t message[20]={0};
        const bool copied=!ble_hs_mbuf_to_flat(event->notify_rx.om,message,sizeof(message),&length);
        portENTER_CRITICAL(&notification_mux);
        if(scan_active) {
            if(notification_armed&&!notification_received&&copied) {
                memcpy(link.notification_message,message,length);
                link.notification_length=length;notification_received=true;
            } else notification_duplicate=true;
        } else if(copied) {
            memcpy(link.notification_message,message,length);link.notification_length=length;
            if(length==20 && message[0]==1 && message[1]==0) {
                memcpy(link.iv,message+4,16);link.have_iv=true;
            }
        } else link.notification_length=0;
        ++link.notification_sequence;
        portEXIT_CRITICAL(&notification_mux);
        skac_crypto_zero(message,sizeof(message));xSemaphoreGive(link.notification);
    }
    return 0;
}
static int service_found(uint16_t connection, const struct ble_gatt_error *error,
                         const struct ble_gatt_svc *found, void *arg)
{
    (void)connection; if (!current(arg)) return 0;
    if (!error->status && found) { link.first=found->start_handle; link.last=found->end_handle; }
    else finish(error->status==BLE_HS_EDONE && link.first ? 0 : BLE_HS_ENOENT);
    return 0;
}
static int characteristic_found(uint16_t connection, const struct ble_gatt_error *error,
                                const struct ble_gatt_chr *found, void *arg)
{
    (void)connection; if (!current(arg)) return 0;
    if (!error->status && found) {
        if (link.tx && found->def_handle>link.tx && found->def_handle-1<link.tx_end)
            link.tx_end=found->def_handle-1;
        if (!ble_uuid_cmp(&found->uuid.u,&rx.u)) link.rx=found->val_handle;
        if (!ble_uuid_cmp(&found->uuid.u,&tx.u)) link.tx=found->val_handle;
    } else finish(error->status==BLE_HS_EDONE && link.rx && link.tx ? 0 : BLE_HS_ENOENT);
    return 0;
}
static int descriptor_found(uint16_t connection, const struct ble_gatt_error *error,
                            uint16_t characteristic, const struct ble_gatt_dsc *found, void *arg)
{
    (void)connection; (void)characteristic; if (!current(arg)) return 0;
    if (!error->status && found && ble_uuid_u16(&found->uuid.u)==0x2902) link.cccd=found->handle;
    else if (error->status) finish(error->status==BLE_HS_EDONE && link.cccd ? 0 : BLE_HS_ENOENT);
    return 0;
}
static int written(uint16_t connection, const struct ble_gatt_error *error,
                    struct ble_gatt_attr *attribute, void *arg)
{
    (void)connection; (void)attribute; if (current(arg)) finish(error->status); return 0;
}
static bool write_value(uint16_t handle, const uint8_t *value, size_t length)
{
    drain();
    return link.connected && wait_for(ble_gattc_write_flat(link.connection,handle,value,(uint16_t)length,written,job()));
}
static bool command(mbedtls_svc_key_id_t key, uint8_t slot, const uint8_t *plain, size_t length)
{
    if (length>16) return false;
    uint8_t frame[20]={0x57,slot,link.iv[0],link.iv[1]};
    psa_cipher_operation_t operation=PSA_CIPHER_OPERATION_INIT;
    size_t written_bytes=0, tail=0;
    psa_status_t result=psa_cipher_encrypt_setup(&operation,key,PSA_ALG_CTR);
    if (result==PSA_SUCCESS) result=psa_cipher_set_iv(&operation,link.iv,16);
    if (result==PSA_SUCCESS) result=psa_cipher_update(&operation,plain,length,frame+4,16,&written_bytes);
    if (result==PSA_SUCCESS && written_bytes<=16)
        result=psa_cipher_finish(&operation,frame+4+written_bytes,16-written_bytes,&tail);
    psa_cipher_abort(&operation);
    while (xSemaphoreTake(link.notification,0)==pdTRUE) {}
    const bool ok=result==PSA_SUCCESS && written_bytes+tail==length && write_value(link.rx,frame,4+length);
    skac_crypto_zero(frame,sizeof(frame));
    // Some manufacturer commands do not notify. The GATT write proves delivery
    // only; runtime verified credential events are the association proof.
    if (ok) xSemaphoreTake(link.notification,pdMS_TO_TICKS(500));
    return ok; // A peer may disconnect after receiving the final command.
}
esp_err_t touch_pair_run(uint8_t own_address_type, const ble_addr_t *target,
    const uint8_t communication_key[16], uint8_t slot, const uint8_t shared_key[16],
    const uint8_t lock_mac[6], const char **error, void (*progress)(unsigned,const char *))
{
    *error="Previous BLE connection is still closing";
    if(!central_available())return ESP_ERR_INVALID_STATE;
    *error="BLE provisioning resources unavailable";
    if (!link.complete) link.complete=xSemaphoreCreateBinary();
    if (!link.notification) link.notification=xSemaphoreCreateBinary();
    if (!link.complete || !link.notification) return ESP_ERR_NO_MEM;
    atomic_fetch_add(&generation,1);
    link.first=link.last=link.rx=link.tx=link.cccd=0;
    link.have_iv=false; link.connected=false; drain();
    while (xSemaphoreTake(link.notification,0)==pdTRUE) {}
    mbedtls_svc_key_id_t key=MBEDTLS_SVC_KEY_ID_INIT;
    psa_key_attributes_t attributes=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes,PSA_KEY_TYPE_AES); psa_set_key_bits(&attributes,128);
    psa_set_key_algorithm(&attributes,PSA_ALG_CTR); psa_set_key_usage_flags(&attributes,PSA_KEY_USAGE_ENCRYPT);
    esp_err_t result=ESP_FAIL;
    *error="Could not initialize provisioning cipher";
    if (skac_crypto_init()!=SKAC_OK || psa_import_key(&attributes,communication_key,16,&key)!=PSA_SUCCESS) goto done;
    if (progress) progress(1,"Connecting to your keypad");
    *error="Cannot connect to selected Touch; wake it and keep it nearby";
    link.result = BLE_HS_ETIMEOUT;
    const int started = ble_gap_connect(own_address_type,target,8000,NULL,gap,job());
    if (!wait_for(started)) {
        ESP_LOGW("touch", "central connect failed: start=%d completion=%d", started, link.result);
        goto done;
    }
    if (progress) progress(2,"Discovering keypad services");
    *error="Touch GATT service not available"; drain();
    if (!wait_for(ble_gattc_disc_svc_by_uuid(link.connection,&service.u,service_found,job()))) goto done;
    link.tx_end=link.last; drain();
    if (!wait_for(ble_gattc_disc_all_chrs(link.connection,link.first,link.last,characteristic_found,job()))) goto done;
    drain();
    if (!wait_for(ble_gattc_disc_all_dscs(link.connection,link.tx,link.tx_end,descriptor_found,job()))) goto done;
    const uint8_t subscribe[2]={1,0};
    if (!write_value(link.cccd,subscribe,2)) goto done;
    *error="Touch did not open a provisioning session; check account and pairing state";
    if (progress) progress(3,"Opening the setup session");
    const uint8_t opening[8]={0x57,0,0,0,0x0f,0x21,3,slot};
    if (!write_value(link.rx,opening,8)) goto done;
    if (!link.have_iv) xSemaphoreTake(link.notification,pdMS_TO_TICKS(4000));
    if (!link.have_iv) goto done;
    // Protocol fields below are observed wire facts, not translated source.
    // All GATT writes are required; no ignored failed writes or CTR runtime path.
    const uint8_t enter[]={0x0f,0x52,1,7,0}, prepare[]={6,3}, open_slot[]={0x0f,0x20,3,0x88,0x69};
    const uint8_t finalize[]={0x0f,0x52,2,2,0x10,0xff,5,6,0,8,9,4,5,7}, finish_pair[]={0x0f,0x53,1,6};
    uint8_t half[13]={0x0f,0x20,4,0x88,0}, target_mac[9]={6,1,0x88};
    *error="Provisioning write interrupted; association is uncertain, retry on the isolated Touch";
    if (progress) progress(4,"Preparing the association");
    if (!command(key,slot,enter,sizeof(enter)) || !command(key,slot,prepare,sizeof(prepare)) ||
        !command(key,slot,open_slot,sizeof(open_slot))) goto done;
    if (progress) progress(5,"Transferring the shared key");
    for (unsigned part=0;part<2;part++) {
        half[4]=(uint8_t)part; memcpy(half+5,shared_key+8*part,8);
        const bool ok=command(key,slot,half,sizeof(half)); skac_crypto_zero(half+5,8);
        if (!ok) goto done;
    }
    // esp_mac interface order is most-significant byte first, as on the wire.
    if (progress) progress(6,"Assigning this controller");
    memcpy(target_mac+3,lock_mac,6);
    if (!command(key,slot,target_mac,sizeof(target_mac)) || !command(key,slot,finalize,sizeof(finalize)) ||
        !command(key,slot,finish_pair,sizeof(finish_pair))) goto done;
    if (progress) progress(7,"Configuration sent");
    result=ESP_OK; *error=NULL;
done:
    if (link.connected) {
        drain(); ble_gap_terminate(link.connection,BLE_ERR_REM_USER_CONN_TERM);
        xSemaphoreTake(link.complete,pdMS_TO_TICKS(3000));
        atomic_fetch_add(&generation,1);
    } else {
        // Invalidate before cancel: an already queued success is closed by gap().
        atomic_fetch_add(&generation,1);
        ble_gap_conn_cancel();
    }
    psa_destroy_key(key); psa_reset_key_attributes(&attributes);
    skac_crypto_zero(link.iv,sizeof(link.iv)); link.have_iv=false;
    skac_crypto_zero(link.notification_message,sizeof(link.notification_message));
    link.notification_length=0;
    return result;
}

static void scan_report(touch_nfc_scan_report_t *report, touch_nfc_scan_update_fn update)
{
    if (update) update(report);
}

static bool scan_receive(uint8_t *message, size_t capacity, size_t *length)
{
    *length=0;
    if (xSemaphoreTake(link.notification,pdMS_TO_TICKS(8000))!=pdTRUE) return false;
    bool valid=false;
    portENTER_CRITICAL(&notification_mux);
    if(link.connected&&notification_received&&!notification_duplicate&&link.notification_length&&link.notification_length<=capacity) {
        *length=link.notification_length;memcpy(message,link.notification_message,*length);valid=true;
    }
    notification_armed=false;notification_received=false;
    skac_crypto_zero(link.notification_message,sizeof(link.notification_message));link.notification_length=0;
    portEXIT_CRITICAL(&notification_mux);
    return valid;
}

static bool scan_no_stale_notification(void)
{
    // A delayed/duplicate prior reply must never be mistaken for the next slot.
    vTaskDelay(pdMS_TO_TICKS(50));
    portENTER_CRITICAL(&notification_mux);
    const bool clean=!notification_duplicate&&!notification_received;
    portEXIT_CRITICAL(&notification_mux);
    return clean&&xSemaphoreTake(link.notification,0)!=pdTRUE;
}

static bool scan_arm_notification(void)
{
    bool armed=false;
    portENTER_CRITICAL(&notification_mux);
    if(!notification_duplicate&&!notification_received) {
        notification_armed=true;armed=true;
    }
    portEXIT_CRITICAL(&notification_mux);
    return armed;
}

static bool scan_open_session(uint8_t slot, const uint8_t key[16], uint8_t nonce[12],
                              touch_nfc_scan_report_t *report,
                              touch_nfc_scan_update_fn update)
{
    uint8_t opening[8], message[20];size_t length=0;
    snprintf(report->phase,sizeof(report->phase),"Opening GCM session");
    scan_report(report,update);
    skac_nfc_bench_opening(opening);
    link.have_iv=false;
    if (!scan_no_stale_notification() || !scan_arm_notification() || !write_value(link.rx,opening,sizeof(opening)) ||
        !scan_receive(message,sizeof(message),&length)) {
        snprintf(report->error,sizeof(report->error),"No unambiguous GCM session response for slot %u",slot);
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        skac_crypto_zero(opening,sizeof(opening));skac_crypto_zero(message,sizeof(message));
        return false;
    }
    report->session_reply_seen=true;
    report->session_reply_length=(uint16_t)length;
    report->session_reply_status=message[0];
    report->session_mode_reported=length==20 && message[0]==1;
    report->session_reply_mode=report->session_mode_reported ? message[2] : 0;
    const skac_nfc_bench_result_t result=skac_nfc_bench_handshake(message,length,nonce);
    if (result==SKAC_NFC_BENCH_SESSION_READY) {
        report->gcm_session_open=true;
        report->connected=link.connected;
        skac_crypto_zero(opening,sizeof(opening));skac_crypto_zero(message,sizeof(message));
        if (!scan_no_stale_notification()) {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"Duplicate or delayed session reply made slot attribution ambiguous");
            return false;
        }
        return true;
    }
    report->have_status=length>0;
    report->last_status=length ? message[0] : 0;
    if (result==SKAC_NFC_BENCH_DEVICE_REJECTED) {
        report->outcome=TOUCH_NFC_SCAN_FAIL;
        snprintf(report->error,sizeof(report->error),"Keypad rejected GCM session setup (status %u; status is not GCM-authenticated)",report->last_status);
    } else if (result==SKAC_NFC_BENCH_UNSUPPORTED) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"Keypad did not negotiate supported GCM for slot %u",slot);
    } else {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"Unexpected session reply: %u bytes, status %u; NFC query not sent for slot %u",
            (unsigned)length,(unsigned)message[0],(unsigned)slot);
    }
    skac_crypto_zero(opening,sizeof(opening));skac_crypto_zero(message,sizeof(message));
    return false;
}

esp_err_t touch_nfc_scan_run(uint8_t own_address_type, const ble_addr_t *target,
    const uint8_t shared_key[16], touch_nfc_scan_report_t *report,
    touch_nfc_scan_update_fn update)
{
    if (!target || !shared_key || !report) return ESP_ERR_INVALID_ARG;
    memset(report,0,sizeof(*report));
    report->outcome=TOUCH_NFC_SCAN_RUNNING;
    snprintf(report->phase,sizeof(report->phase),"Connecting");
    if(!central_available()) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;report->connected=true;
        snprintf(report->error,sizeof(report->error),"Previous BLE connection is still closing; no request sent");
        return ESP_ERR_INVALID_STATE;
    }
    if (!link.complete) link.complete=xSemaphoreCreateBinary();
    if (!link.notification) link.notification=xSemaphoreCreateBinary();
    if (!link.complete || !link.notification) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"BLE diagnostic resources unavailable");
        return ESP_ERR_NO_MEM;
    }
    atomic_fetch_add(&generation,1);
    link.first=link.last=link.rx=link.tx=link.cccd=0;
    link.connected=false;link.have_iv=false;link.notification_length=0;
    skac_crypto_zero(link.notification_message,sizeof(link.notification_message));
    portENTER_CRITICAL(&notification_mux);scan_active=true;notification_armed=false;
    notification_received=false;notification_duplicate=false;portEXIT_CRITICAL(&notification_mux);
    drain();while(xSemaphoreTake(link.notification,0)==pdTRUE) {}
    const void *scan_job=job();
    uint8_t nonce[12]={0},body[5]={0},frame[9]={0},cipher[16]={0},tag[2]={0},message[20]={0};
    size_t message_length=0;
    const uint64_t started_ms=(uint64_t)esp_timer_get_time()/1000u;
    link.result=BLE_HS_ETIMEOUT;
    int start=ble_gap_connect(own_address_type,target,8000,NULL,gap,(void *)scan_job);
    if (!wait_for(start)) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        report->connected=false;
        snprintf(report->error,sizeof(report->error),"Could not connect to the associated keypad; response was not an authorization decision");
        goto cleanup;
    }
    report->connected=true;scan_report(report,update);
    snprintf(report->phase,sizeof(report->phase),"Discovering services");
    scan_report(report,update);
    link.first=link.last=link.rx=link.tx=link.cccd=0;
    drain();
    if (!wait_for(ble_gattc_disc_svc_by_uuid(link.connection,&service.u,service_found,(void *)scan_job))) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"Keypad GATT service discovery timed out or failed");goto cleanup;
    }
    link.tx_end=link.last;drain();
    if (!wait_for(ble_gattc_disc_all_chrs(link.connection,link.first,link.last,characteristic_found,(void *)scan_job))) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"Keypad GATT characteristics unavailable");goto cleanup;
    }
    drain();
    if (!wait_for(ble_gattc_disc_all_dscs(link.connection,link.tx,link.tx_end,descriptor_found,(void *)scan_job))) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"Keypad notification characteristic unavailable");goto cleanup;
    }
    const uint8_t subscribe[2]={1,0};
    if (!write_value(link.cccd,subscribe,sizeof(subscribe))) {
        report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
        snprintf(report->error,sizeof(report->error),"Could not subscribe to keypad responses");goto cleanup;
    }

    for (uint8_t slot=0;slot<SKAC_KEYPAD_MAINTENANCE_SLOT_COUNT;slot++) {
        if ((uint64_t)esp_timer_get_time()/1000u-started_ms>=180000u) {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"Scan time limit reached; remaining slots were not queried");break;
        }
        snprintf(report->phase,sizeof(report->phase),"Scanning slot %u of 100",(unsigned)slot+1u);
        report->gcm_session_open=false;
        if (!scan_open_session(slot,shared_key,nonce,report,update)) break;
        if (skac_nfc_bench_request(slot,body)!=SKAC_OK) {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"Could not encode read-only occupancy request");break;
        }
        const skac_result_t sealed=skac_touch_seal(shared_key,nonce,body,5,cipher,tag);
        if (sealed!=SKAC_OK) {
            report->outcome=TOUCH_NFC_SCAN_FAIL;report->verification_failures++;
            snprintf(report->error,sizeof(report->error),"GCM request construction failed");break;
        }
        frame[0]=0x57;frame[1]=SKAC_NFC_BENCH_KEY_ID;frame[2]=tag[0];frame[3]=tag[1];memcpy(frame+4,cipher,5);
        if (!scan_no_stale_notification() || !scan_arm_notification() || !write_value(link.rx,frame,9) ||
            !scan_receive(message,sizeof(message),&message_length)) {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"No response for slot %u; timeout does not establish rejection",slot);
            report->connected=link.connected;break;
        }
        uint8_t status=0;skac_nfc_bench_occupancy_t occupancy=SKAC_NFC_BENCH_OCCUPANCY_UNKNOWN;
        const skac_nfc_bench_result_t decoded=skac_nfc_bench_response(shared_key,nonce,
            message,message_length,&status,&occupancy);
        report->last_status=message_length ? message[0] : 0;report->have_status=message_length>0;
        ++report->scanned;
        if(decoded==SKAC_NFC_BENCH_VERIFIED||decoded==SKAC_NFC_BENCH_EMPTY_CANDIDATE||
           decoded==SKAC_NFC_BENCH_DEVICE_REJECTED||decoded==SKAC_NFC_BENCH_INCONCLUSIVE)
            ++report->verified_replies;
        if (decoded==SKAC_NFC_BENCH_VERIFIED) {
            if (occupancy==SKAC_NFC_BENCH_OCCUPIED && report->occupied_count<100) {
                report->occupied[report->occupied_count++]=slot;
            } else if(occupancy==SKAC_NFC_BENCH_EMPTY) {
                ++report->empty_count;
            } else {
                ++report->verification_failures;report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
                snprintf(report->error,sizeof(report->error),"Verified response had an unknown occupancy result for slot %u",slot);break;
            }
        } else if(decoded==SKAC_NFC_BENCH_EMPTY_CANDIDATE) {
            ++report->empty_count;
        } else if(decoded==SKAC_NFC_BENCH_DEVICE_REJECTED) {
            report->outcome=TOUCH_NFC_SCAN_FAIL;
            snprintf(report->error,sizeof(report->error),"Keypad returned rejection status %u; status is not GCM-authenticated",status);break;
        } else if(decoded==SKAC_NFC_BENCH_BAD_TAG || decoded==SKAC_NFC_BENCH_WRONG_KEY) {
            ++report->verification_failures;report->outcome=TOUCH_NFC_SCAN_FAIL;
            snprintf(report->error,sizeof(report->error),"GCM verification failed for slot %u",slot);break;
        } else {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"Malformed or ambiguous response for slot %u",slot);break;
        }
        if (!scan_no_stale_notification()) {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"Duplicate or delayed response made slot attribution ambiguous");break;
        }
        report->connected=link.connected;
        scan_report(report,update);
    }
    if(report->outcome==TOUCH_NFC_SCAN_RUNNING) {
        report->outcome=report->occupied_count ? TOUCH_NFC_SCAN_PASS : TOUCH_NFC_SCAN_INCONCLUSIVE;
        if(!report->occupied_count)
            snprintf(report->error,sizeof(report->error),"All %u replies were empty-status candidates without authenticated absence",report->scanned);
        else snprintf(report->error,sizeof(report->error),"Read-only occupancy scan completed");
    }
cleanup:
    snprintf(report->phase,sizeof(report->phase),"Restoring keypad link");scan_report(report,update);
    if(link.connected) {
        bool disconnected=false;
        for(unsigned attempt=0;attempt<2&&!disconnected;attempt++) {
            drain();const int stopped=ble_gap_terminate(link.connection,BLE_ERR_REM_USER_CONN_TERM);
            if(!stopped)xSemaphoreTake(link.complete,pdMS_TO_TICKS(3000));
            struct ble_gap_conn_desc descriptor;
            disconnected=!link.connected || ble_gap_conn_find(link.connection,&descriptor)!=0;
        }
        if(disconnected)link.connected=false;
        else atomic_store(&pending_cleanup,(unsigned)link.connection+1u);
        atomic_fetch_add(&generation,1);
        report->connected=link.connected;
        if(!disconnected) {
            report->outcome=TOUCH_NFC_SCAN_INCONCLUSIVE;
            snprintf(report->error,sizeof(report->error),"BLE disconnect was not confirmed; occupancy result is inconclusive");
        }
    } else {
        atomic_fetch_add(&generation,1);ble_gap_conn_cancel();
        report->connected=false;
    }
    skac_crypto_zero(nonce,sizeof(nonce));skac_crypto_zero(body,sizeof(body));
    skac_crypto_zero(frame,sizeof(frame));skac_crypto_zero(cipher,sizeof(cipher));
    skac_crypto_zero(tag,sizeof(tag));skac_crypto_zero(message,sizeof(message));
    skac_crypto_zero(link.iv,sizeof(link.iv));link.have_iv=false;
    portENTER_CRITICAL(&notification_mux);
    scan_active=false;notification_armed=false;notification_received=false;notification_duplicate=false;
    skac_crypto_zero(link.notification_message,sizeof(link.notification_message));link.notification_length=0;
    portEXIT_CRITICAL(&notification_mux);
    report->gcm_session_open=false;
    snprintf(report->phase,sizeof(report->phase),"Completed");
    scan_report(report,update);
    return report->outcome==TOUCH_NFC_SCAN_FAIL ? ESP_FAIL : report->outcome==TOUCH_NFC_SCAN_PASS ? ESP_OK : ESP_ERR_TIMEOUT;
}
