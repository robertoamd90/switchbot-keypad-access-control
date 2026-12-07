#!/usr/bin/env python3
"""Compile and exercise the production OTA HTTP functions with typed host SDK stubs."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "components/web_manager/web_manager.c"


def extract_function(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"production function signature missing: {signature}")
    opening = source.find("{", start)
    if opening < 0:
        raise AssertionError(f"body missing for {signature}")
    depth = 0
    in_string = None
    escaped = False
    line_comment = block_comment = False
    i = opening
    while i < len(source):
        ch = source[i]
        nxt = source[i + 1] if i + 1 < len(source) else ""
        if line_comment:
            if ch == "\n":
                line_comment = False
        elif block_comment:
            if ch == "*" and nxt == "/":
                block_comment = False
                i += 1
        elif in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == in_string:
                in_string = None
        elif ch == "/" and nxt == "/":
            line_comment = True
            i += 1
        elif ch == "/" and nxt == "*":
            block_comment = True
            i += 1
        elif ch in ('"', "'"):
            in_string = ch
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start : i + 1]
        i += 1
    raise AssertionError(f"unterminated production function body: {signature}")


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ESP_OK 0
#define ESP_FAIL -1
#define pdPASS 1
#define pdFAIL 0
#define pdTRUE 1
#define pdFALSE 0
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(v) (v)
#define ESP_IMAGE_HEADER_MAGIC 0xe9
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432u
#define SKAC_DIAG_OTA_STARTED 1
#define SKAC_DIAG_OTA_FAILED 2
#define SKAC_DIAG_OTA_STAGED 3
typedef int esp_err_t;
typedef void *TaskHandle_t;
typedef struct { uint8_t magic, chip_id; } esp_image_header_t;
typedef struct { uint8_t bytes[8]; } esp_image_segment_header_t;
typedef struct { uint32_t magic_word; char project_name[32], version[32]; } esp_app_desc_t;
typedef struct { size_t size; uint8_t chip_id; } esp_partition_t;
typedef struct { const char *type; size_t content_len, read; const unsigned char *body; } httpd_req_t;
typedef struct ota_upload_session { int marker; } ota_upload_session_t;
static esp_partition_t next_partition={.size=65536}, running_partition={.chip_id=7};
static unsigned task_create_calls, task_delete_calls, notify_calls, pause_true_calls, pause_false_calls;
static unsigned begin_calls, write_calls, finish_calls, abort_calls, diagnostic_calls, json_calls, error_calls;
static int task_create_result=pdPASS, pause_result=ESP_OK, begin_result=ESP_OK, fail_write_at, finish_result=ESP_OK;
static bool boot_selected, restarted;
static const char *last_error, *last_json;
static ota_upload_session_t session;
static unsigned char image[2048];
static int64_t esp_timer_get_time(void){return 1;}
static const esp_partition_t *esp_ota_get_next_update_partition(void *p){(void)p;return &next_partition;}
static const esp_partition_t *esp_ota_get_running_partition(void){return &running_partition;}
static esp_err_t esp_partition_read(const esp_partition_t *p,size_t o,void *d,size_t n){(void)p;(void)o;esp_image_header_t h={.chip_id=7};memcpy(d,&h,n);return ESP_OK;}
static bool valid_write_type(httpd_req_t *r,const char *t){return r&&r->type&&!strcmp(r->type,t);}
static esp_err_t send_error(httpd_req_t *r,const char *s){(void)r;last_error=s;++error_calls;return ESP_OK;}
static void send_json(httpd_req_t *r,const char *s){(void)r;last_json=s;++json_calls;}
static int httpd_req_recv(httpd_req_t *r,char *out,size_t wanted){size_t left=r->content_len-r->read;if(!left)return -1;if(wanted>left)wanted=left;memcpy(out,r->body+r->read,wanted);r->read+=wanted;return (int)wanted;}
static int xTaskCreate(void (*fn)(void *),const char *name,uint32_t stack,void *arg,unsigned pri,TaskHandle_t *out){(void)fn;(void)name;(void)stack;(void)arg;(void)pri;++task_create_calls;if(task_create_result!=pdPASS)return task_create_result;*out=(void *)1;return pdPASS;}
static void vTaskDelete(TaskHandle_t t){(void)t;++task_delete_calls;}
static void xTaskNotifyGive(TaskHandle_t t){(void)t;++notify_calls;}
static uint32_t ulTaskNotifyTake(int clear,uint32_t wait){(void)clear;(void)wait;return 1;}
static void vTaskDelay(uint32_t ticks){(void)ticks;}
static void esp_restart(void){restarted=true;}
static esp_err_t access_manager_pause_outputs(bool paused){if(paused){++pause_true_calls;return pause_result;}++pause_false_calls;return ESP_OK;}
static esp_err_t access_history_flush(void){return ESP_OK;}
static void skac_console_emit(int code,uint64_t ms){(void)code;(void)ms;++diagnostic_calls;}
static esp_err_t ota_manager_upload_begin(size_t n,ota_upload_session_t **out){(void)n;++begin_calls;if(begin_result==ESP_OK)*out=&session;return begin_result;}
static esp_err_t ota_manager_upload_write(ota_upload_session_t *s,const void *p,size_t n){(void)s;(void)p;(void)n;++write_calls;return fail_write_at==(int)write_calls?ESP_FAIL:ESP_OK;}
static esp_err_t ota_manager_upload_finish(ota_upload_session_t *s){(void)s;++finish_calls;if(finish_result==ESP_OK)boot_selected=true;return finish_result;}
static void ota_manager_upload_abort(ota_upload_session_t *s){(void)s;++abort_calls;}
static void make_request(httpd_req_t *req,size_t tail){
 memset(image,0,sizeof(image));
 esp_image_header_t h={.magic=ESP_IMAGE_HEADER_MAGIC,.chip_id=7};
 esp_app_desc_t d={.magic_word=ESP_APP_DESC_MAGIC_WORD};strcpy(d.project_name,"skac");strcpy(d.version,"0.1.0+4m-dev-v2");
 memcpy(image,&h,sizeof(h));memcpy(image+sizeof(h)+sizeof(esp_image_segment_header_t),&d,sizeof(d));
 *req=(httpd_req_t){.type="application/octet-stream",.content_len=sizeof(h)+sizeof(esp_image_segment_header_t)+sizeof(d)+tail,.body=image};
}
static void reset_case(void){task_create_calls=task_delete_calls=notify_calls=pause_true_calls=pause_false_calls=0;begin_calls=write_calls=finish_calls=abort_calls=diagnostic_calls=json_calls=error_calls=0;task_create_result=pdPASS;pause_result=begin_result=finish_result=ESP_OK;fail_write_at=0;boot_selected=restarted=false;last_error=last_json=NULL;}
'''

TESTS = r'''
static void test_task_alloc_failure(void){reset_case();task_create_result=pdFAIL;httpd_req_t r;make_request(&r,16);assert(upload_firmware(&r)==ESP_OK);assert(task_create_calls==1&&pause_true_calls==0&&begin_calls==0&&write_calls==0&&notify_calls==0&&task_delete_calls==0&&!boot_selected);}
static void test_pause_failure(void){reset_case();pause_result=ESP_FAIL;httpd_req_t r;make_request(&r,16);assert(upload_firmware(&r)==ESP_OK);assert(task_create_calls==1&&pause_true_calls==1&&pause_false_calls==0&&begin_calls==0&&task_delete_calls==1&&notify_calls==0&&!boot_selected);}
static void test_begin_failure(void){reset_case();begin_result=ESP_FAIL;httpd_req_t r;make_request(&r,16);assert(upload_firmware(&r)==ESP_OK);assert(pause_true_calls==1&&pause_false_calls==1&&begin_calls==1&&write_calls==0&&abort_calls==0&&task_delete_calls==1&&notify_calls==0&&!boot_selected);}
static void test_write_failure(void){reset_case();fail_write_at=1;httpd_req_t r;make_request(&r,16);assert(upload_firmware(&r)==ESP_OK);assert(begin_calls==1&&write_calls==1&&abort_calls==1&&pause_false_calls==1&&task_delete_calls==1&&notify_calls==0&&!boot_selected);}
static void test_finish_failure(void){reset_case();finish_result=ESP_FAIL;httpd_req_t r;make_request(&r,16);assert(upload_firmware(&r)==ESP_OK);assert(begin_calls==1&&write_calls==2&&finish_calls==1&&abort_calls==0&&pause_false_calls==1&&task_delete_calls==1&&notify_calls==0&&!boot_selected);}
static void test_success(void){reset_case();httpd_req_t r;make_request(&r,16);assert(upload_firmware(&r)==ESP_OK);assert(begin_calls==1&&write_calls==2&&finish_calls==1&&abort_calls==0&&pause_true_calls==1&&pause_false_calls==0&&task_delete_calls==0&&notify_calls==1&&boot_selected&&json_calls==1&&strstr(last_json,"restarting"));}
int main(void){
 const unsigned prefix=sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t);
 assert(prefix<1024);
 test_task_alloc_failure();test_pause_failure();test_begin_failure();test_write_failure();test_finish_failure();test_success();
 puts("PASS extracted OTA upload lifecycle: allocation, pause, begin/write/finish failures, selected slot and notify ordering");return 0;
}
'''


def main() -> None:
    source = SOURCE.read_text()
    reboot = extract_function(source, "static void update_reboot(void *arg)")
    upload = extract_function(source, "static esp_err_t upload_firmware(httpd_req_t *req)")
    required = [
        "xTaskCreate(update_reboot", "access_manager_pause_outputs(true)",
        "ota_manager_upload_begin", "ota_manager_upload_write",
        "ota_manager_upload_finish", "ota_manager_upload_abort",
        "access_manager_pause_outputs(false)", "xTaskNotifyGive(reboot)",
    ]
    for token in required:
        if token not in upload:
            raise AssertionError(f"production upload function lost required lifecycle operation: {token}")
    if upload.index("xTaskCreate(update_reboot") > upload.index("access_manager_pause_outputs(true)"):
        raise AssertionError("restart task must be reserved before outputs are paused")
    if upload.index("send_json(req,\"{\\\"ok\\\":true") > upload.index("xTaskNotifyGive(reboot)"):
        raise AssertionError("client response must be sent before restart notification")
    program = PRELUDE + "\n" + reboot + "\n" + upload + "\n" + TESTS
    with tempfile.TemporaryDirectory(prefix="skac-update-order-") as tmp:
        c_path = Path(tmp) / "test_update_order.c"
        binary = Path(tmp) / "test_update_order"
        c_path.write_text(program)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", str(c_path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
