#!/usr/bin/env python3
"""Exercise MQTT configuration and initialization with in-memory SDK mocks."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/mqtt_manager/mqtt_manager.c"


def extract_function(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"production function missing: {signature}")
    opening = source.find("{", start)
    depth = 0
    quote = None
    escaped = line_comment = block_comment = False
    index = opening
    while index < len(source):
        ch = source[index]
        nxt = source[index + 1] if index + 1 < len(source) else ""
        if line_comment:
            if ch == "\n":
                line_comment = False
        elif block_comment:
            if ch == "*" and nxt == "/":
                block_comment = False
                index += 1
        elif quote:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                quote = None
        elif ch == "/" and nxt == "/":
            line_comment = True
            index += 1
        elif ch == "/" and nxt == "*":
            block_comment = True
            index += 1
        elif ch in ('"', "'"):
            quote = ch
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start : index + 1]
        index += 1
    raise AssertionError(f"unterminated production function: {signature}")


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef int esp_err_t;
typedef void *SemaphoreHandle_t;
typedef void *nvs_handle_t;
typedef enum { MQTT_STATUS_NOT_CONFIG, MQTT_STATUS_DISABLED, MQTT_STATUS_WAITING_NET,
               MQTT_STATUS_CONNECTING, MQTT_STATUS_ERROR } mqtt_status_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_NO_MEM 0x105
#define ESP_ERR_INVALID_STATE 0x103
#define NVS_READWRITE 1
#define NVS_READONLY 0
#define ESP_LOGE(...) ((void)0)
#define portMAX_DELAY UINT32_MAX
static size_t fixture_strlcpy(char *dst,const char *src,size_t cap){size_t len=strlen(src);if(cap){size_t copy=len<cap-1?len:cap-1;memcpy(dst,src,copy);dst[copy]=0;}return len;}
#define strlcpy fixture_strlcpy
static int mutex_token;
static SemaphoreHandle_t s_op_mutex=&mutex_token;
static bool s_network_available;
static mqtt_status_t s_status=MQTT_STATUS_NOT_CONFIG;
static unsigned lock_depth, open_calls, close_calls, commit_calls, set_calls;
static unsigned connect_calls, destroy_calls, status_calls, zeroize_calls;
static int open_result=ESP_OK, fail_set_at, commit_result=ESP_OK;
static bool runtime_ready=true;
static char saved_password[64]="saved-secret";
static char staged_host[128],staged_port[8],staged_user[64],staged_password[64],staged_tls[4];
static unsigned staged_enabled;
static char durable_host[128],durable_port[8],durable_user[64],durable_password[64],durable_tls[4];
static unsigned durable_enabled;
static bool zeroize_all_zero;
static int xSemaphoreTake(SemaphoreHandle_t mutex,uint32_t timeout){assert(mutex==s_op_mutex&&timeout==portMAX_DELAY);++lock_depth;return 1;}
static int xSemaphoreGive(SemaphoreHandle_t mutex){assert(mutex==s_op_mutex&&lock_depth==1);--lock_depth;return 1;}
static bool ensure_runtime_state(void){return runtime_ready;}
static bool load_saved_config(char *host,size_t h,uint32_t *port,char *user,size_t u,char *pass,size_t s,bool *tls){strlcpy(host,"broker.local",h);*port=1883;strlcpy(user,"operator",u);strlcpy(pass,saved_password,s);*tls=false;return true;}
static esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *handle){
    assert(!strcmp(name,"mqtt") && (mode==NVS_READWRITE || mode==NVS_READONLY));
    ++open_calls;
    if(open_result!=ESP_OK)return open_result;
    *handle=(void *)1;
    if(mode==NVS_READWRITE){
        memset(staged_host,0,sizeof(staged_host));
        memset(staged_port,0,sizeof(staged_port));
        memset(staged_user,0,sizeof(staged_user));
        memset(staged_password,0,sizeof(staged_password));
        memset(staged_tls,0,sizeof(staged_tls));
        staged_enabled=0;
    }
    return ESP_OK;
}
static esp_err_t nvs_get_u8(nvs_handle_t h,const char *key,uint8_t *value){
    assert(h==(void *)1 && !strcmp(key,"enabled"));
    *value=(uint8_t)durable_enabled;
    return ESP_OK;
}
static bool load_credentials(char *host,size_t h,char *port,size_t p,char *user,size_t u,
                             char *pass,size_t s,bool *tls){
    strlcpy(host,durable_host,h); strlcpy(port,durable_port,p); strlcpy(user,durable_user,u);
    strlcpy(pass,durable_password,s); *tls=!strcmp(durable_tls,"1");
    return host[0] && port[0];
}
static esp_err_t nvs_set_str(nvs_handle_t handle,const char *key,const char *value){assert(handle==(void *)1);++set_calls;if(fail_set_at==(int)set_calls)return ESP_FAIL;char *dst=NULL;size_t cap=0;if(!strcmp(key,"host")){dst=staged_host;cap=sizeof(staged_host);}else if(!strcmp(key,"port")){dst=staged_port;cap=sizeof(staged_port);}else if(!strcmp(key,"user")){dst=staged_user;cap=sizeof(staged_user);}else if(!strcmp(key,"pass")){dst=staged_password;cap=sizeof(staged_password);}else if(!strcmp(key,"tls")){dst=staged_tls;cap=sizeof(staged_tls);}else assert(false);strlcpy(dst,value,cap);return ESP_OK;}
static esp_err_t nvs_set_u8(nvs_handle_t handle,const char *key,uint8_t value){assert(handle==(void *)1&&!strcmp(key,"enabled"));++set_calls;if(fail_set_at==(int)set_calls)return ESP_FAIL;staged_enabled=value;return ESP_OK;}
static esp_err_t nvs_commit(nvs_handle_t handle){assert(handle==(void *)1);++commit_calls;if(commit_result!=ESP_OK)return commit_result;strlcpy(durable_host,staged_host,sizeof(durable_host));strlcpy(durable_port,staged_port,sizeof(durable_port));strlcpy(durable_user,staged_user,sizeof(durable_user));strlcpy(durable_password,staged_password,sizeof(durable_password));strlcpy(durable_tls,staged_tls,sizeof(durable_tls));durable_enabled=staged_enabled;return ESP_OK;}
static void nvs_close(nvs_handle_t handle){assert(handle==(void *)1);++close_calls;}
static void destroy_client(void){++destroy_calls;}
static void set_status(mqtt_status_t status){s_status=status;++status_calls;}
static void mqtt_connect_broker_locked(const char *host,uint32_t port,const char *user,const char *pass,bool tls){assert(lock_depth==1);assert(host&&user&&pass);assert(port>0);(void)tls;++connect_calls;}
static void mbedtls_platform_zeroize(void *ptr,size_t size){unsigned char *p=ptr;memset(ptr,0,size);zeroize_all_zero=true;for(size_t i=0;i<size;i++)if(p[i]!=0)zeroize_all_zero=false;++zeroize_calls;}
static void reset_case(void){lock_depth=open_calls=close_calls=commit_calls=set_calls=connect_calls=destroy_calls=status_calls=zeroize_calls=0;open_result=ESP_OK;fail_set_at=0;commit_result=ESP_OK;runtime_ready=true;s_network_available=false;s_status=MQTT_STATUS_NOT_CONFIG;strcpy(saved_password,"saved-secret");memset(durable_host,0,sizeof(durable_host));memset(durable_port,0,sizeof(durable_port));memset(durable_user,0,sizeof(durable_user));memset(durable_password,0,sizeof(durable_password));memset(durable_tls,0,sizeof(durable_tls));durable_enabled=0;zeroize_all_zero=false;}
'''

TESTS = r'''
static void test_boot_init(void){
    reset_case();
    assert(mqtt_init() && s_status==MQTT_STATUS_DISABLED);
    durable_enabled=1;
    assert(mqtt_init() && s_status==MQTT_STATUS_NOT_CONFIG);
    strcpy(durable_host,"broker.local");
    strcpy(durable_port,"1883");
    assert(mqtt_init() && s_status==MQTT_STATUS_WAITING_NET);
    runtime_ready=false;
    assert(!mqtt_init() && s_status==MQTT_STATUS_ERROR);
    assert(durable_enabled==1 && !strcmp(durable_host,"broker.local"));
    assert(set_calls==0 && commit_calls==0 && connect_calls==0 && open_calls==close_calls);
}
static esp_err_t update(const char *host,const char *user,const char *password,bool pass_provided,bool enabled){return mqtt_configure_api(host,1883,user,password,false,pass_provided,enabled);}
static void test_disabled_saves_without_connect(void){reset_case();s_network_available=true;assert(update("broker.local","operator","new-secret",true,false)==ESP_OK);assert(!strcmp(durable_host,"broker.local")&&!strcmp(durable_port,"1883")&&!strcmp(durable_user,"operator")&&!strcmp(durable_password,"new-secret")&&!strcmp(durable_tls,"0")&&durable_enabled==0);assert(connect_calls==0&&destroy_calls==1&&s_status==MQTT_STATUS_DISABLED&&lock_depth==0);assert(zeroize_calls==1&&zeroize_all_zero);}
static void test_enabled_waits_or_connects(void){reset_case();assert(update("broker.local","operator","pw",true,true)==ESP_OK);assert(connect_calls==0&&destroy_calls==1&&s_status==MQTT_STATUS_WAITING_NET);reset_case();s_network_available=true;assert(update("broker.local","operator","pw",true,true)==ESP_OK);assert(connect_calls==1&&destroy_calls==0&&s_status==MQTT_STATUS_NOT_CONFIG);assert(zeroize_calls==1&&zeroize_all_zero&&lock_depth==0);}
static void test_password_preserve_and_explicit_clear(void){reset_case();assert(update("broker.local","operator","",false,true)==ESP_OK);assert(!strcmp(durable_password,"saved-secret"));assert(update("broker.local","operator","",true,true)==ESP_OK);assert(durable_password[0]==0&&zeroize_calls==2&&zeroize_all_zero);}
static void test_new_broker_needs_password(void){reset_case();assert(update("other.local","operator","",false,true)==ESP_ERR_INVALID_STATE);assert(open_calls==0&&set_calls==0&&connect_calls==0&&lock_depth==0&&zeroize_calls==1&&zeroize_all_zero);assert(mqtt_configure_api("broker.local",8883,"operator","",false,false,true)==ESP_ERR_INVALID_STATE);assert(mqtt_configure_api("broker.local",1883,"operator","",true,false,true)==ESP_ERR_INVALID_STATE);assert(update("other.local","operator","typed",true,true)==ESP_OK&&!strcmp(durable_password,"typed"));}
static void test_validation_and_storage_failure_do_not_mutate_client(void){reset_case();assert(update("", "operator", "pw", true, true)==ESP_ERR_INVALID_ARG);assert(update("https://broker", "operator", "pw", true, true)==ESP_ERR_INVALID_ARG);assert(open_calls==0&&set_calls==0&&connect_calls==0&&destroy_calls==0&&status_calls==0);
 reset_case();s_network_available=true;open_result=ESP_FAIL;assert(update("broker.local","operator","pw",true,true)==ESP_FAIL);assert(connect_calls==0&&destroy_calls==0&&status_calls==0&&lock_depth==0&&zeroize_calls==1&&zeroize_all_zero);
 reset_case();s_network_available=true;fail_set_at=3;assert(update("broker.local","operator","pw",true,true)==ESP_FAIL);assert(connect_calls==0&&destroy_calls==0&&status_calls==0&&lock_depth==0&&close_calls==1&&commit_calls==0&&zeroize_calls==1&&zeroize_all_zero);
 reset_case();s_network_available=true;commit_result=ESP_FAIL;assert(update("broker.local","operator","pw",true,true)==ESP_FAIL);assert(connect_calls==0&&destroy_calls==0&&status_calls==0&&lock_depth==0&&close_calls==1&&zeroize_calls==1&&zeroize_all_zero);
}
int main(void){test_boot_init();test_disabled_saves_without_connect();test_enabled_waits_or_connects();test_password_preserve_and_explicit_clear();test_new_broker_needs_password();test_validation_and_storage_failure_do_not_mutate_client();puts("PASS extracted MQTT config persistence/runtime lifecycle (mock NVS only)");return 0;}
'''


def main() -> None:
    source = SOURCE.read_text()
    function = extract_function(source, "bool mqtt_init(") + "\n" + extract_function(source, "esp_err_t mqtt_configure_api(")
    with tempfile.TemporaryDirectory(prefix="skac-mqtt-configure-") as tmp:
        c_path = Path(tmp) / "test_mqtt_configure.c"
        binary = Path(tmp) / "test_mqtt_configure"
        c_path.write_text(PRELUDE + "\n" + function + "\n" + TESTS)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                        "-Wshadow", "-Wpedantic", "-fsanitize=address,undefined",
                        "-fno-omit-frame-pointer", str(c_path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
