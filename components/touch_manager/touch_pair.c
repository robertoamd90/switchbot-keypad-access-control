// SPDX-License-Identifier: GPL-3.0-only
// Independent synchronous worker over public native NimBLE/PSA APIs.
#include "touch_pair.h"
#include "skac_crypto.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "psa/crypto.h"
#include <string.h>
#include <stdatomic.h>
#include "esp_log.h"

static atomic_uint generation;
static void *job(void) { return (void *)(uintptr_t)atomic_load(&generation); }
static bool current(void *argument) { return (uintptr_t)argument==atomic_load(&generation); }
static struct {
    SemaphoreHandle_t complete, notification;
    uint16_t connection, first, last, rx, tx, cccd, tx_end;
    int result;
    uint8_t iv[16];
    bool have_iv, connected;
} link;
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
        if (event->type == BLE_GAP_EVENT_CONNECT && !event->connect.status)
            ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
    }
    if (event->type==BLE_GAP_EVENT_CONNECT) {
        link.connected=event->connect.status==0;
        link.connection=event->connect.conn_handle;
        finish(event->connect.status);
    } else if (event->type==BLE_GAP_EVENT_DISCONNECT) {
        link.connected=false; finish(BLE_HS_ENOTCONN); xSemaphoreGive(link.notification);
    } else if (event->type==BLE_GAP_EVENT_NOTIFY_RX && event->notify_rx.attr_handle==link.tx) {
        uint8_t message[20]; uint16_t length=0;
        if (!ble_hs_mbuf_to_flat(event->notify_rx.om,message,sizeof(message),&length) &&
            length==20 && message[0]==1 && message[1]==0) {
            memcpy(link.iv,message+4,16); link.have_iv=true;
        }
        skac_crypto_zero(message,sizeof(message)); xSemaphoreGive(link.notification);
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
    // Connection establishment failure (HCI 0x3E) hit 12 of 40 attempts on
    // the Relay under Wi-Fi coexistence; it is transient, so retry it bounded.
    for (unsigned attempt=1;;attempt++) {
        link.result = BLE_HS_ETIMEOUT; drain();
        while (xSemaphoreTake(link.notification,0)==pdTRUE) {}
        const int started = ble_gap_connect(own_address_type,target,8000,NULL,gap,job());
        if (wait_for(started)) break;
        ESP_LOGW("touch", "central connect attempt %u failed: start=%d completion=%d",
                 attempt, started, link.result);
        const bool retry = !started && !link.connected && attempt<5 &&
            (link.result==BLE_HS_ENOTCONN || link.result==BLE_HS_HCI_ERR(BLE_ERR_CONN_ESTABLISHMENT));
        if (!retry) goto done;
        atomic_fetch_add(&generation,1);
        vTaskDelay(pdMS_TO_TICKS(150));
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
    return result;
}
