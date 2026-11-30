#!/usr/bin/env python3
"""Exercise the production GAP callback's late-connect and scan-mailbox paths."""
from pathlib import Path
import subprocess
import tempfile

from test_gpio_lifecycle import extract_function


root = Path(__file__).resolve().parents[2]
source = (root / "components/touch_manager/touch_pair.c").read_text()
callback = extract_function(source, "static int gap(struct ble_gap_event *event, void *arg)")
scan_worker = extract_function(
    source,
    "esp_err_t touch_nfc_scan_run(uint8_t own_address_type, const ble_addr_t *target,",
)
mailbox_wipe = scan_worker.rfind(
    "skac_crypto_zero(link.notification_message,sizeof(link.notification_message));link.notification_length=0;"
)
assert mailbox_wipe >= 0, "scan worker must wipe the notification mailbox during cleanup"
cleanup_start = scan_worker.rfind("portENTER_CRITICAL(&notification_mux);", 0, mailbox_wipe)
assert cleanup_start >= 0, "mailbox cleanup must use its critical section"
cleanup_end = scan_worker.find("portEXIT_CRITICAL(&notification_mux);", mailbox_wipe)
assert cleanup_end >= 0, "scan worker must clear mailbox state during cleanup"
cleanup = scan_worker[cleanup_start:cleanup_end + len("portEXIT_CRITICAL(&notification_mux);")]

shim = r'''
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <stdatomic.h>

#define BLE_GAP_EVENT_CONNECT 1
#define BLE_GAP_EVENT_DISCONNECT 2
#define BLE_GAP_EVENT_NOTIFY_RX 3
#define BLE_ERR_REM_USER_CONN_TERM 19
#define BLE_HS_ENOTCONN 7
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)(mux))
#define portEXIT_CRITICAL(mux) ((void)(mux))

struct ble_gap_event {
    int type;
    struct { int conn_handle, status; } connect;
    struct { struct { int conn_handle; } conn; } disconnect;
    struct { int attr_handle; void *om; } notify_rx;
};
struct fake_mbuf { uint8_t bytes[32]; uint16_t length; };
static struct {
    bool connected, have_iv;
    int connection, tx, notification;
    uint8_t iv[16];
    uint8_t notification_message[20];
    uint16_t notification_length;
    uint32_t notification_sequence;
} link;
static portMUX_TYPE notification_mux=portMUX_INITIALIZER_UNLOCKED;
static bool scan_active, notification_armed, notification_received, notification_duplicate;
static unsigned signals, closed;
static atomic_uint pending_cleanup;
static bool current(void *arg){return (uintptr_t)arg==2u;}
static void finish(int result){(void)result; ++signals;}
static void xSemaphoreGive(int sem){(void)sem; ++signals;}
static void ble_gap_terminate(int handle,int reason){assert(reason==BLE_ERR_REM_USER_CONN_TERM);closed=(unsigned)handle;}
static int ble_hs_mbuf_to_flat(void *buf,void *out,unsigned capacity,uint16_t *length){
    const struct fake_mbuf *message=buf;
    if(!message||!out||!length||message->length>capacity)return -1;
    memcpy(out,message->bytes,message->length);*length=message->length;return 0;
}
static void skac_crypto_zero(void *memory,unsigned length){memset(memory,0,length);}
'''

cases = r'''
int main(void){
    const void *active=(void *)(uintptr_t)2u;
    const void *stale=(void *)(uintptr_t)1u;
    struct ble_gap_event event={.type=BLE_GAP_EVENT_CONNECT,.connect={.conn_handle=17,.status=0}};

    // A late success from a cancelled generation closes only its own handle.
    link.connected=true;link.connection=41;closed=0;signals=0;
    event.connect.conn_handle=9;gap(&event,(void *)stale);
    assert(closed==9 && link.connected && link.connection==41 && signals==0);
    assert(atomic_load(&pending_cleanup)==10u);
    // A stale failure is inert; a disconnect from the active old handle clears it.
    event.connect.status=1;closed=0;gap(&event,(void *)stale);
    assert(closed==0 && link.connected && link.connection==41);
    event.type=BLE_GAP_EVENT_DISCONNECT;event.disconnect.conn.conn_handle=99;
    gap(&event,(void *)stale);assert(link.connected && signals==0);
    assert(atomic_load(&pending_cleanup)==10u);
    event.disconnect.conn.conn_handle=9;gap(&event,(void *)stale);
    assert(atomic_load(&pending_cleanup)==0u && link.connected);
    event.disconnect.conn.conn_handle=41;gap(&event,(void *)stale);
    assert(!link.connected && signals==0);

    // Current-generation connect completes normally.
    memset(&event,0,sizeof(event));event.type=BLE_GAP_EVENT_CONNECT;
    event.connect.conn_handle=17;event.connect.status=0;gap(&event,(void *)active);
    assert(link.connected && link.connection==17 && signals==1);

    // An unsolicited scan notification poisons attribution without retaining it.
    struct fake_mbuf mbuf={.bytes={1,2,3,4},.length=4};
    event.type=BLE_GAP_EVENT_NOTIFY_RX;event.notify_rx.attr_handle=link.tx;event.notify_rx.om=&mbuf;
    scan_active=true;notification_armed=false;notification_received=false;notification_duplicate=false;
    memset(link.notification_message,0,sizeof(link.notification_message));link.notification_length=0;
    gap(&event,(void *)active);
    assert(notification_duplicate && !notification_received && link.notification_length==0);
    assert(link.notification_message[0]==0 && signals==2);

    // The first notification after arming is copied to the bounded mailbox.
    scan_active=true;notification_armed=true;notification_received=false;notification_duplicate=false;
    gap(&event,(void *)active);
    assert(notification_received && !notification_duplicate && link.notification_length==4);
    assert(!memcmp(link.notification_message,mbuf.bytes,4));

    // A second notification marks the scan ambiguous and cannot overwrite the first.
    mbuf.bytes[0]=9;gap(&event,(void *)active);
    assert(notification_duplicate && notification_received && link.notification_length==4);
    assert(link.notification_message[0]==1);

    // A value larger than the destination is rejected by the mbuf copy shim and
    // marks the active scan ambiguous without retaining partial bytes.
    scan_active=true;notification_armed=true;notification_received=false;notification_duplicate=false;
    memset(link.notification_message,0,sizeof(link.notification_message));link.notification_length=0;
    mbuf.length=21;gap(&event,(void *)active);
    assert(notification_duplicate && !notification_received && link.notification_length==0);
    assert(link.notification_message[0]==0);

    // Outside scanning, a correctly shaped opening response sets the session IV.
    scan_active=false;notification_armed=false;notification_received=false;notification_duplicate=false;
    mbuf.length=20;memset(mbuf.bytes,0,sizeof(mbuf.bytes));mbuf.bytes[0]=1;mbuf.bytes[1]=0;
    for(unsigned i=0;i<16;i++)mbuf.bytes[4+i]=(uint8_t)(i+1);
    gap(&event,(void *)active);
    assert(link.have_iv && link.iv[0]==1 && link.iv[15]==16);

    // Execute the actual mailbox wipe/reset statements from scan cleanup.
    scan_active=true;notification_armed=true;notification_received=true;notification_duplicate=true;
    memset(link.notification_message,0xa5,sizeof(link.notification_message));link.notification_length=20;
    cleanup_mailbox_test();
    assert(!scan_active && !notification_armed && !notification_received && !notification_duplicate);
    assert(link.notification_length==0);
    for(unsigned i=0;i<sizeof(link.notification_message);i++)assert(link.notification_message[i]==0);
}
'''

cleanup_function = f"static void cleanup_mailbox_test(void){{{cleanup}}}\n"
with tempfile.TemporaryDirectory() as temporary:
    c_file = Path(temporary, "late.c")
    executable = Path(temporary, "test-late")
    c_file.write_text(shim + callback + cleanup_function + cases)
    subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", str(c_file), "-o", str(executable)], check=True)
    subprocess.run([executable], check=True)
