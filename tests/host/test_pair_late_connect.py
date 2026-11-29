#!/usr/bin/env python3
"""A late successful GAP connection must close only the obsolete handle."""
from pathlib import Path
import subprocess
import tempfile
from test_gpio_lifecycle import extract_function

root=Path(__file__).resolve().parents[2]
source=(root/'components/touch_manager/touch_pair.c').read_text()
callback=extract_function(source, 'static int gap(struct ble_gap_event *event, void *arg)')
shim=r'''
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>
#define BLE_GAP_EVENT_CONNECT 1
#define BLE_GAP_EVENT_DISCONNECT 2
#define BLE_GAP_EVENT_NOTIFY_RX 3
#define BLE_ERR_REM_USER_CONN_TERM 19
#define BLE_HS_ENOTCONN 7
struct ble_gap_event {
    int type;
    struct { int conn_handle,status; } connect;
    struct { int attr_handle; void *om; } notify_rx;
};
static struct { bool connected, have_iv; int connection,tx,notification; uint8_t iv[16]; } link;
static unsigned signals, closed;
static bool current(void *arg){return (uintptr_t)arg==2;}
static void finish(int result){(void)result; ++signals;}
static void xSemaphoreGive(int sem){(void)sem; ++signals;}
static void ble_gap_terminate(int handle,int reason){assert(reason==19);closed=handle;}
static int ble_hs_mbuf_to_flat(void *buf,void*out,unsigned n,uint16_t *size){
    (void)buf;(void)out;(void)n;(void)size;return -1;
}
static void skac_crypto_zero(void *p,unsigned n){memset(p,0,n);}
'''
cases=r'''
int main(void){
    struct ble_gap_event ev={.type=BLE_GAP_EVENT_CONNECT,.connect={.conn_handle=17}};
    gap(&ev,(void*)2);assert(link.connected && link.connection==17 && signals==1);
    ev.connect.conn_handle=9;
    gap(&ev,(void*)1);assert(closed==9 && link.connected && link.connection==17 && signals==1);
    ev.connect.status=1;closed=0;gap(&ev,(void*)1);assert(!closed && signals==1);
    ev.type=BLE_GAP_EVENT_DISCONNECT;gap(&ev,(void*)1);assert(link.connected && signals==1);
    gap(&ev,(void*)2);assert(!link.connected && signals==3);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    c=Path(tmp,'late.c');c.write_text(shim+callback+cases);exe=Path(tmp,'test')
    subprocess.run(['cc','-Wall','-Wextra','-Werror',str(c),'-o',str(exe)],check=True)
    subprocess.run([exe],check=True)
