#!/usr/bin/env python3
"""Interleave MQTT reconnect with disable/broker changes and recover failed client starts."""
from pathlib import Path
import re
import subprocess
import tempfile
from test_mqtt_configure import extract_function

ROOT = Path(__file__).resolve().parents[2]
MQTT = (ROOT / "components/mqtt_manager/mqtt_manager.c").read_text()
ACCESS = (ROOT / "components/access_manager/access_manager.c").read_text()
MQTT_FUNCTIONS = [
    "static bool load_saved_config(",
    "static bool saved_enabled(void)",
    "static void network_changed_locked(bool available)",
    "void mqtt_set_network_available(bool available)",
    "void mqtt_retry_failed_start(void)",
    "esp_err_t mqtt_configure_api(",
    "esp_err_t mqtt_disconnect(void)",
]
CFLAGS = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wshadow", "-Wno-unused-function",
          "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]

MQTT_PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int esp_err_t;
typedef void *SemaphoreHandle_t;
typedef void *nvs_handle_t;
typedef enum { MQTT_STATUS_NOT_CONFIG, MQTT_STATUS_DISABLED, MQTT_STATUS_WAITING_NET,
               MQTT_STATUS_CONNECTING, MQTT_STATUS_UP, MQTT_STATUS_ERROR } mqtt_status_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_NO_MEM 0x105
#define NVS_READWRITE 1
#define NVS_READONLY 0
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGI(tag, ...) ((void)(tag))
#define portMAX_DELAY UINT32_MAX
static const char *TAG = "mqtt";
static size_t fixture_strlcpy(char *dst,const char *src,size_t cap){size_t len=strlen(src);if(cap){size_t n=len<cap-1?len:cap-1;memcpy(dst,src,n);dst[n]=0;}return len;}
#define strlcpy fixture_strlcpy
static int mutex_token, client_token;
static SemaphoreHandle_t s_op_mutex=&mutex_token;
static void *s_client;
static bool s_network_available;
static mqtt_status_t s_status;
static unsigned lock_depth, connect_calls, failing_starts;
static char connected_host[128];
static char host_saved[128], port_saved[8]="1883", user_saved[64], pass_saved[64], tls_saved[4]="0";
static uint8_t enabled_saved=1;
static void (*interleave)(void);
static bool interleave_after_read, config_read;
static bool ensure_runtime_state(void){return true;}
static int xSemaphoreTake(SemaphoreHandle_t m,uint32_t t){
    assert(m==s_op_mutex&&t==portMAX_DELAY);
    // A competing operation that wins the mutex before this caller.
    if(interleave&&(!interleave_after_read||config_read)){void (*run)(void)=interleave;interleave=NULL;run();}
    assert(lock_depth==0);++lock_depth;return 1;}
static int xSemaphoreGive(SemaphoreHandle_t m){assert(m==s_op_mutex&&lock_depth==1);--lock_depth;return 1;}
static void set_status(mqtt_status_t status){s_status=status;}
static void destroy_client(void){assert(lock_depth==1);s_client=NULL;}
static void mbedtls_platform_zeroize(void *p,size_t n){memset(p,0,n);}
static bool load_saved_password(char *out,size_t n){strlcpy(out,pass_saved,n);return out[0];}
static esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *h){(void)mode;assert(!strcmp(name,"mqtt")&&lock_depth==1);*h=(void *)1;return ESP_OK;}
static esp_err_t nvs_get_u8(nvs_handle_t h,const char *k,uint8_t *v){(void)h;assert(!strcmp(k,"enabled")&&lock_depth==1);*v=enabled_saved;return ESP_OK;}
static esp_err_t nvs_set_u8(nvs_handle_t h,const char *k,uint8_t v){(void)h;assert(!strcmp(k,"enabled"));enabled_saved=v;return ESP_OK;}
static esp_err_t nvs_set_str(nvs_handle_t h,const char *k,const char *v){
    (void)h;
    if(!strcmp(k,"host")){strlcpy(host_saved,v,sizeof(host_saved));}
    else if(!strcmp(k,"port")){strlcpy(port_saved,v,sizeof(port_saved));}
    else if(!strcmp(k,"user")){strlcpy(user_saved,v,sizeof(user_saved));}
    else if(!strcmp(k,"pass")){strlcpy(pass_saved,v,sizeof(pass_saved));}
    else if(!strcmp(k,"tls")){strlcpy(tls_saved,v,sizeof(tls_saved));}
    else{assert(false);}
    return ESP_OK;
}
static esp_err_t nvs_commit(nvs_handle_t h){(void)h;return ESP_OK;}
static void nvs_close(nvs_handle_t h){(void)h;}
static bool load_credentials(char *host,size_t hn,char *port,size_t pn,char *user,size_t un,char *pass,size_t sn,bool *tls){
    assert(lock_depth==1);config_read=true;strlcpy(host,host_saved,hn);strlcpy(port,port_saved,pn);strlcpy(user,user_saved,un);
    strlcpy(pass,pass_saved,sn);*tls=!strcmp(tls_saved,"1");return host[0]&&port[0];}
static void mqtt_connect_broker_locked(const char *host,uint32_t port,const char *user,const char *pass,bool tls){
    (void)port;(void)user;(void)pass;(void)tls;assert(lock_depth==1);++connect_calls;s_client=NULL;
    strlcpy(connected_host,host,sizeof(connected_host));
    if(failing_starts){--failing_starts;set_status(s_network_available?MQTT_STATUS_ERROR:MQTT_STATUS_WAITING_NET);return;}
    s_client=&client_token;set_status(MQTT_STATUS_CONNECTING);}
'''

MQTT_CASES = r'''
static void reset(const char *host){
    s_client=NULL;s_network_available=false;s_status=MQTT_STATUS_WAITING_NET;lock_depth=connect_calls=failing_starts=0;
    connected_host[0]=0;strlcpy(host_saved,host,sizeof(host_saved));enabled_saved=1;interleave=NULL;
    interleave_after_read=config_read=false;}
static void disable_now(void){assert(mqtt_disconnect()==ESP_OK);}
static void replace_broker(void){assert(mqtt_configure_api("broker-b",1883,"","",false,true,true)==ESP_OK);}
int main(void){
    // A disable that wins the race is not overwritten by the reconnect.
    reset("broker-a");interleave=disable_now;mqtt_set_network_available(true);
    assert(connect_calls==0&&!s_client&&s_status==MQTT_STATUS_DISABLED&&enabled_saved==0&&lock_depth==0);
    mqtt_set_network_available(false);assert(s_status==MQTT_STATUS_DISABLED);
    mqtt_set_network_available(true);assert(connect_calls==0&&s_status==MQTT_STATUS_DISABLED);

    // A broker replacement that wins the race is the only client started.
    reset("broker-a");interleave=replace_broker;mqtt_set_network_available(true);
    assert(connect_calls==1&&!strcmp(connected_host,"broker-b")&&s_client&&s_status==MQTT_STATUS_CONNECTING);

    // A competitor between the settings read and client start must be impossible:
    // the decision and start share one critical section, so it can only run after.
    reset("broker-a");interleave=disable_now;interleave_after_read=true;mqtt_set_network_available(true);
    assert(connect_calls==1&&!strcmp(connected_host,"broker-a")&&interleave==disable_now);
    interleave=NULL;disable_now();assert(!s_client&&s_status==MQTT_STATUS_DISABLED);
    reset("broker-a");interleave=replace_broker;interleave_after_read=true;mqtt_set_network_available(true);
    assert(connect_calls==1&&!strcmp(connected_host,"broker-a")&&interleave==replace_broker);
    interleave=NULL;replace_broker();assert(connect_calls==2&&!strcmp(connected_host,"broker-b"));

    // The persisted disabled bit is honoured even if runtime status lagged.
    reset("broker-a");enabled_saved=0;mqtt_set_network_available(true);
    assert(connect_calls==0&&s_status==MQTT_STATUS_DISABLED);

    // A transient client init/start failure is retried on the same network.
    reset("broker-a");failing_starts=1;mqtt_set_network_available(true);
    assert(connect_calls==1&&!s_client&&s_status==MQTT_STATUS_ERROR);
    mqtt_retry_failed_start();assert(connect_calls==2&&s_client&&s_status==MQTT_STATUS_CONNECTING);
    mqtt_retry_failed_start();assert(connect_calls==2);

    // An existing client reconnects by itself; retries never replace it.
    s_status=MQTT_STATUS_ERROR;mqtt_retry_failed_start();assert(connect_calls==2&&s_status==MQTT_STATUS_ERROR);

    // No retry while offline, disabled, or after a concurrent disable.
    reset("broker-a");failing_starts=1;mqtt_set_network_available(true);mqtt_set_network_available(false);
    mqtt_retry_failed_start();assert(connect_calls==1&&s_status==MQTT_STATUS_WAITING_NET);
    reset("broker-a");failing_starts=1;mqtt_set_network_available(true);interleave=disable_now;
    mqtt_retry_failed_start();assert(connect_calls==1&&!s_client&&s_status==MQTT_STATUS_DISABLED);
    reset("");s_network_available=true;s_status=MQTT_STATUS_ERROR;
    mqtt_retry_failed_start();assert(connect_calls==0&&s_status==MQTT_STATUS_NOT_CONFIG);
    assert(lock_depth==0);
    return 0;
}
'''

WORKER_PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
static bool ip_up;static uint64_t clock_ms;static unsigned network_calls,retry_calls;static bool last_network;
static bool wifi_get_sta_ip(char *ip,size_t n){if(ip_up)snprintf(ip,n,"192.0.2.1");return ip_up;}
static uint64_t now_ms(void){return clock_ms;}
static void mqtt_set_network_available(bool a){++network_calls;last_network=a;}
static void mqtt_retry_failed_start(void){++retry_calls;}
'''

WORKER_CASES = r'''
int main(void){
    bool network=false;uint64_t retry=0;
    for(clock_ms=0;clock_ms<5000;clock_ms+=250)mqtt_track_network(&network,&retry);
    assert(network_calls==0&&retry_calls==0);
    ip_up=true;
    for(;clock_ms<65000;clock_ms+=250)mqtt_track_network(&network,&retry);
    assert(network_calls==1&&last_network);
    // One transition at 5 s, then one bounded retry per MQTT_START_RETRY_MS.
    assert(retry_calls==(65000u-5000u-1u)/MQTT_START_RETRY_MS);
    ip_up=false;mqtt_track_network(&network,&retry);
    assert(network_calls==2&&!last_network);
    const unsigned before=retry_calls;
    for(clock_ms+=250;clock_ms<200000;clock_ms+=250)mqtt_track_network(&network,&retry);
    assert(retry_calls==before&&network_calls==2);
    return 0;
}
'''


def build_and_run(tmp: str, name: str, code: str) -> None:
    c_path = Path(tmp) / f"{name}.c"
    binary = Path(tmp) / name
    c_path.write_text(code)
    subprocess.run(CFLAGS + [str(c_path), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def main() -> None:
    mqtt = "\n".join(extract_function(MQTT, signature) for signature in MQTT_FUNCTIONS)
    retry = re.search(r"^#define MQTT_START_RETRY_MS \d+u$", ACCESS, re.M)
    assert retry, "MQTT_START_RETRY_MS missing"
    tracker = extract_function(ACCESS, "static void mqtt_track_network(")
    worker = extract_function(ACCESS, "static void mqtt_worker(void *arg)")
    assert "mqtt_track_network(&network, &retry_ms);" in worker
    assert "mqtt_set_network_available" not in worker and "mqtt_retry_failed_start" not in worker
    with tempfile.TemporaryDirectory(prefix="skac-mqtt-reconnect-") as tmp:
        build_and_run(tmp, "mqtt_reconnect", MQTT_PRELUDE + mqtt + MQTT_CASES)
        build_and_run(tmp, "mqtt_retry_rate", WORKER_PRELUDE + retry.group(0) + "\n" + tracker + WORKER_CASES)
    print("PASS MQTT reconnect serialization and bounded failed-start retry")


if __name__ == "__main__":
    main()
