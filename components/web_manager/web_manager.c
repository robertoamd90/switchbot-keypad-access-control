// SPDX-License-Identifier: GPL-3.0-only
// Adapted from robertoamd90/blu-button-bridge at
// bf5822b2f4822e2722da7d9a2818482e5dfdd87b. See THIRD_PARTY_NOTICES.md.
// BBB HTTP helper/route structure retained; SKAC setup/Wi-Fi-only routes.
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "cJSON.h"
#include "mbedtls/base64.h"
#include "mbedtls/platform_util.h"
#include "auth_manager.h"
#include "wifi_manager.h"
#include "web_manager.h"
#include "web_setup_gate.h"
#include "touch_manager.h"
#include "access_manager.h"
#include "access_http_send.h"
#include "access_view.h"
#include "access_expand.h"
#ifndef SKAC_HTTP_HOST_TEST
#include "access_history.h"
#include "device_backup.h"
#endif
#include "mqtt_manager.h"
#ifndef SKAC_HTTP_HOST_TEST
#include "ota_manager.h"
#include "skac_console.h"
#include "skac_resources.h"
#include "esp_ota_ops.h"
#include "esp_app_format.h"
#include "esp_app_desc.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif
extern const uint8_t index_html_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t index_html_gz_end[] asm("_binary_index_html_gz_end");
extern const uint8_t handoff_html_start[] asm("_binary_wifi_handoff_html_start");
extern const uint8_t handoff_html_end[] asm("_binary_wifi_handoff_html_end");
static bool send_auth_challenge(httpd_req_t *req)
{
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"SKAC\", charset=\"UTF-8\"");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "Authentication required");
    return false;
}

static bool read_basic_auth_credentials(httpd_req_t *req, char *username,
    size_t username_len, char *password, size_t password_len)
{
    if (!req || !username || !password || !username_len || !password_len) return false;
    char header[160]={0};
    unsigned char decoded[AUTH_MANAGER_USERNAME_MAX+AUTH_MANAGER_PASSWORD_MAX+4]={0};
    size_t decoded_len=0;
    bool valid=false;
    const size_t length=httpd_req_get_hdr_value_len(req,"Authorization");
    if (!length || length>=sizeof(header) ||
        httpd_req_get_hdr_value_str(req,"Authorization",header,sizeof(header))!=ESP_OK ||
        strncmp(header,"Basic ",6)) goto done;
    if (mbedtls_base64_decode(decoded,sizeof(decoded)-1,&decoded_len,
        (const unsigned char *)(header+6),strlen(header+6))!=0 ||
        memchr(decoded,0,decoded_len)) goto done;
    decoded[decoded_len]=0;
    char *separator=strchr((char *)decoded,':');
    if (!separator) goto done;
    *separator=0;
    if (strlen((char *)decoded)>=username_len || strlen(separator+1)>=password_len) goto done;
    strlcpy(username,(char *)decoded,username_len);
    strlcpy(password,separator+1,password_len);
    valid=true;
done:
    mbedtls_platform_zeroize(header,sizeof(header));
    mbedtls_platform_zeroize(decoded,sizeof(decoded));
    return valid;
}

static esp_err_t read_body(httpd_req_t *req, char *buf, size_t buf_len)
{
    if (req->content_len == 0) { buf[0] = '\0'; return ESP_OK; }
    if (req->content_len >= buf_len) return ESP_FAIL;
    int received = 0, total = (int)req->content_len;
#ifndef SKAC_HTTP_HOST_TEST
    const int64_t deadline=esp_timer_get_time()+10000000;
#endif
    while (received < total) {
        int ret = httpd_req_recv(req, buf + received, total - received);
        if (ret <= 0) return ESP_FAIL;
#ifndef SKAC_HTTP_HOST_TEST
        if(esp_timer_get_time()>deadline)return ESP_FAIL;
#endif
        received += ret;
    }
    buf[received] = '\0';
    return ESP_OK;
}

static void send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
}

static void send_cjson(httpd_req_t *req, cJSON *obj)
{
    char *str = obj ? cJSON_PrintUnformatted(obj) : NULL;
    if (!str) {
        ESP_LOGW("web", "JSON response failed route=%.*s free=%u largest=%u",
                 (int)strcspn(req->uri, "?#"), req->uri,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        cJSON_Delete(obj);
        httpd_resp_set_status(req, "500 Internal Server Error");
        send_json(req, "{\"ok\":false,\"error\":\"json error\"}");
        return;
    }
    cJSON_Delete(obj);
    send_json(req, str);
    cJSON_free(str);
}

static esp_err_t send_error(httpd_req_t *req, const char *msg)
{
    cJSON *obj = cJSON_CreateObject();
    cJSON_AddBoolToObject(obj, "ok", false);
    cJSON_AddStringToObject(obj, "error", msg);
    httpd_resp_set_status(req, "400 Bad Request");
    send_cjson(req, obj);
    return ESP_OK;
}
static bool valid_write(httpd_req_t *req);
static void wipe_json(cJSON *root);
#define TLS_BUSY_ERROR "An HTTPS action is running; retry the change in a few seconds"
// Heavy reads also yield heap to an active TLS session (ADR-040); the UI retries them.
#define TLS_BUSY_READ "An HTTPS action is running; retrying shortly"
static esp_err_t send_error_status(httpd_req_t *req,const char *status,const char *msg)
{
    cJSON *obj=cJSON_CreateObject();
    if(!obj)return ESP_ERR_NO_MEM;
    cJSON_AddBoolToObject(obj,"ok",false);cJSON_AddStringToObject(obj,"error",msg);
    httpd_resp_set_status(req,status);send_cjson(req,obj);return ESP_OK;
}
static esp_err_t action_details_request(httpd_req_t *req)
{
    if(req->method!=HTTP_POST||!valid_write(req))return send_error(req,"Use a same-origin JSON request to read action details");
    char body[160]={0};
    if(!req->content_len||req->content_len>=sizeof(body)||read_body(req,body,sizeof(body))!=ESP_OK||
        memchr(body,0,req->content_len))
        return send_error(req,"Invalid action details request size");
    cJSON *input=cJSON_ParseWithOpts(body,NULL,true);uint32_t id=0,revision=0;
    cJSON *jid=input?cJSON_GetObjectItemCaseSensitive(input,"id"):NULL;
    cJSON *jrevision=input?cJSON_GetObjectItemCaseSensitive(input,"revision"):NULL;
    bool valid=cJSON_IsObject(input)&&cJSON_GetArraySize(input)==2&&cJSON_IsNumber(jid)&&
        cJSON_IsNumber(jrevision)&&jid->valuedouble>=1&&jid->valuedouble<=UINT32_MAX&&
        jrevision->valuedouble>=1&&jrevision->valuedouble<=UINT32_MAX&&
        (double)(uint32_t)jid->valuedouble==jid->valuedouble&&
        (double)(uint32_t)jrevision->valuedouble==jrevision->valuedouble;
    if(valid){id=(uint32_t)jid->valuedouble;revision=(uint32_t)jrevision->valuedouble;}
    cJSON_Delete(input);
    if(!valid)return send_error(req,"Provide a saved action ID and configuration revision");
    cJSON *details=NULL;const char *error=NULL;
    const skac_result_t result=access_view_action_details(id,revision,&details,&error);
    if(result!=SKAC_OK){
        if(result==SKAC_CONFLICT)
            return send_error_status(req,"409 Conflict",error);
        if(result==SKAC_NOT_FOUND)
            return send_error_status(req,"404 Not Found",error);
        if(result==SKAC_PROVIDER_ERROR||result==SKAC_CAPACITY)
            return send_error_status(req,"503 Service Unavailable",error);
        return send_error(req,error?error:"HTTP action details unavailable");
    }
    char *response=cJSON_PrintUnformatted(details);
    if(!response){wipe_json(details);return send_error_status(req,"500 Internal Server Error","Could not build HTTP action details");}
    const size_t response_size=strlen(response);send_json(req,response);
    mbedtls_platform_zeroize(response,response_size);cJSON_free(response);wipe_json(details);return ESP_OK;
}

static void wifi_scan_reply(void *context, esp_err_t error, cJSON *networks)
{
    httpd_req_t *req = context;
    char *body = error == ESP_OK && networks ? cJSON_PrintUnformatted(networks) : NULL;
    cJSON_Delete(networks);
    httpd_resp_set_type(req, "application/json");
    if (error == ESP_ERR_INVALID_STATE) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Wi-Fi is connecting. Wait and scan again.\"}");
    } else if (!body) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Could not search for networks. Try again.\"}");
    } else {
        httpd_resp_sendstr(req, body);
    }
    cJSON_free(body);
    if (httpd_req_async_handler_complete(req) != ESP_OK)
        ESP_LOGE("web", "Wi-Fi scan request cleanup failed");
}

static esp_err_t start_wifi_scan(httpd_req_t *req)
{
    httpd_req_t *async_req = NULL;
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (!wifi_scan_pending()) {
        err = httpd_req_async_handler_begin(req, &async_req);
        if (err == ESP_OK) {
            err = wifi_scan_request(wifi_scan_reply, async_req);
            if (err == ESP_OK) return ESP_OK;  // The worker now owns async_req.
            httpd_req_async_handler_complete(async_req);
        }
    }
    if (err == ESP_ERR_INVALID_STATE) {
        httpd_resp_set_status(req, "409 Conflict");
        send_json(req, "{\"ok\":false,\"error\":\"A network scan is already running. Try again shortly.\"}");
        return ESP_OK;
    }
    httpd_resp_set_status(req, "503 Service Unavailable");
    send_json(req, "{\"ok\":false,\"error\":\"Could not start the network scan. Try again.\"}");
    return ESP_OK;
}

static bool authenticate(httpd_req_t *req)
{
    char username[AUTH_MANAGER_USERNAME_MAX+1]={0}, password[AUTH_MANAGER_PASSWORD_MAX+1]={0};
    const bool ok=auth_manager_status()==ESP_OK && auth_manager_is_enabled() &&
        read_basic_auth_credentials(req,username,sizeof(username),password,sizeof(password)) &&
        auth_manager_verify_credentials(username,password);
    mbedtls_platform_zeroize(username,sizeof(username));
    mbedtls_platform_zeroize(password,sizeof(password));
    if (!ok) send_auth_challenge(req);
    return ok;
}
static bool valid_write_type(httpd_req_t *req,const char *content_type)
{
    char type[48]={0}, origin[128]={0}, host[96]={0}, expected[104]={0};
    if (httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK ||
        strcmp(type,content_type)) return false;
    if (httpd_req_get_hdr_value_len(req,"Origin")) {
        if (httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof(origin))!=ESP_OK ||
            httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host))!=ESP_OK) return false;
        snprintf(expected,sizeof(expected),"http://%s",host);
        if (strcmp(expected,origin)) return false;
    }
    return true; // no CORS/preflight allowance; JSON prevents cross-origin simple writes
}
static bool valid_write(httpd_req_t *req){return valid_write_type(req,"application/json");}
// ADR-044: API requests must name the controller itself, so a page that
// rebinds its own DNS name to this address cannot use the API.
static bool host_allowed(httpd_req_t *req)
{
    char host[96]={0}, ip[16]={0};
    if (httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host))!=ESP_OK) return false;
    const size_t length=strlen(host);
    if (length>3 && !strcmp(host+length-3,":80")) host[length-3]='\0';
    const char *name=wifi_web_host();
    return !strcmp(host,"192.168.4.1") || (wifi_get_sta_ip(ip,sizeof(ip)) && !strcmp(host,ip)) ||
        (wifi_device_hostname()[0] && !strcasecmp(host,wifi_device_hostname())) ||
        (name[0] && !strcasecmp(host,name));
}
static bool is_http_action_request(httpd_req_t *req)
{
    char marker[2]={0};
    return httpd_req_get_hdr_value_len(req,"X-SKAC-HTTP-Action")==1&&
        httpd_req_get_hdr_value_str(req,"X-SKAC-HTTP-Action",marker,sizeof(marker))==ESP_OK&&
        marker[0]=='1';
}
static bool contains_json_nul_escape(const char *json)
{
    for(const char *cursor=json;*cursor;cursor++){
        if(*cursor!='\\')continue;
        const char *escape=cursor;
        while(*cursor=='\\')cursor++;
        if(((size_t)(cursor-escape)&1u)&&!strncmp(cursor,"u0000",5))return true;
        if(!*cursor)break;
        cursor--;
    }
    return false;
}
static void wipe_json(cJSON *root)
{
    cJSON *item=NULL;
    cJSON_ArrayForEach(item,root) if (cJSON_IsString(item) && item->valuestring)
        mbedtls_platform_zeroize(item->valuestring,strlen(item->valuestring));
    cJSON_Delete(root);
}
#ifndef SKAC_HTTP_HOST_TEST
// BBB async SSE transport, adapted to fixed redacted codes and one bounded viewer.
static portMUX_TYPE s_console_stream_lock=portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_console_stream_generation;
static uint64_t s_console_boot;
static uint32_t s_console_stream_active;
typedef struct {
    httpd_req_t *req;
    uint32_t generation;
    bool outputs_sent;
    access_output_snapshot_t outputs;
    // Batch buffers live with the context, not on the 4 KiB task stack (ADR-040 criterion 5).
    skac_console_line_t lines[SKAC_CONSOLE_READ_BATCH];
    char record[320];
} console_stream_ctx_t;
static esp_err_t send_sse_event(httpd_req_t *req, const char *event_name, const char *data)
{
    if (event_name && httpd_resp_send_chunk(req, "event: ", 7) != ESP_OK) return ESP_FAIL;
    if (event_name && httpd_resp_send_chunk(req, event_name, HTTPD_RESP_USE_STRLEN) != ESP_OK) return ESP_FAIL;
    if (event_name && httpd_resp_send_chunk(req, "\n", 1) != ESP_OK) return ESP_FAIL;

    const char *cursor = data ? data : "";
    while (true) {
        const char *line_end = strchr(cursor, '\n');
        if (httpd_resp_send_chunk(req, "data: ", 6) != ESP_OK) return ESP_FAIL;
        if (line_end) {
            if (line_end > cursor &&
                httpd_resp_send_chunk(req, cursor, line_end - cursor) != ESP_OK) {
                return ESP_FAIL;
            }
            if (httpd_resp_send_chunk(req, "\n", 1) != ESP_OK) return ESP_FAIL;
            cursor = line_end + 1;
            continue;
        }
        if (*cursor != '\0' &&
            httpd_resp_send_chunk(req, cursor, HTTPD_RESP_USE_STRLEN) != ESP_OK) {
            return ESP_FAIL;
        }
        if (httpd_resp_send_chunk(req, "\n\n", 2) != ESP_OK) return ESP_FAIL;
        return ESP_OK;
    }
}

static bool console_stream_is_owner(uint32_t generation)
{
    bool is_owner = false;
    portENTER_CRITICAL(&s_console_stream_lock);
    is_owner = (generation == s_console_stream_generation);
    portEXIT_CRITICAL(&s_console_stream_lock);
    return is_owner;
}

static void console_stream_close_all(void)
{
    portENTER_CRITICAL(&s_console_stream_lock);
    ++s_console_stream_generation;
    portEXIT_CRITICAL(&s_console_stream_lock);
}

static uint32_t console_stream_active_count(void)
{
    uint32_t active;
    portENTER_CRITICAL(&s_console_stream_lock);
    active = s_console_stream_active;
    portEXIT_CRITICAL(&s_console_stream_lock);
    return active;
}

static uint32_t console_stream_active_count_callback(void *context)
{
    (void)context;
    return console_stream_active_count();
}

static void console_stream_delay_callback(uint32_t milliseconds, void *context)
{
    (void)context;
    vTaskDelay(pdMS_TO_TICKS(milliseconds));
}

// Ends every viewer and waits past the HTTP server's five-second send timeout
// for its task, async request and stack to be released before cloud allocation.
// A timeout is a failed precondition: callers must not start login/pairing.
static bool console_stream_quiesce(void)
{
    console_stream_close_all();
    return web_setup_wait_for_idle(console_stream_active_count_callback,
                                   console_stream_delay_callback,NULL,6000,50);
}

static void console_stream_task(void *arg)
{
    console_stream_ctx_t *ctx = (console_stream_ctx_t *)arg;
    if (!ctx || !ctx->req) {
        free(ctx);
        vTaskDelete(NULL);
        return;
    }

    httpd_req_t *req = ctx->req;
    uint32_t generation = ctx->generation;

    httpd_resp_set_type(req, "text/event-stream");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(req, "Connection", "keep-alive");
    httpd_resp_set_hdr(req, "X-Accel-Buffering", "no");

    uint64_t cursor = 0;
    TickType_t last_heartbeat = xTaskGetTickCount();
    skac_console_line_t *lines = ctx->lines;

    char boot[24];snprintf(boot,sizeof(boot),"%016llx",(unsigned long long)s_console_boot);
    if(send_sse_event(req,"boot",boot)!=ESP_OK)goto done;
    const TickType_t expires=xTaskGetTickCount()+pdMS_TO_TICKS(30000);
    while (console_stream_is_owner(generation) && (int32_t)(expires-xTaskGetTickCount())>0) {
        // Reuse the existing bounded SSE viewer. Only actual executor/config
        // changes emit a snapshot; remaining pulse time is presentation-only.
        access_output_snapshot_t outputs;
        if(access_manager_output_snapshot(&outputs) &&
           (!ctx->outputs_sent || outputs.boot_id!=ctx->outputs.boot_id || outputs.revision!=ctx->outputs.revision ||
            outputs.count!=ctx->outputs.count || outputs.armed!=ctx->outputs.armed ||
            outputs.fault!=ctx->outputs.fault || outputs.updating!=ctx->outputs.updating ||
            memcmp(outputs.outputs,ctx->outputs.outputs,sizeof(outputs.outputs)))){
            cJSON *state=access_output_snapshot_json(&outputs,outputs.sampled_ms);
            char *payload=state?cJSON_PrintUnformatted(state):NULL;
            cJSON_Delete(state);
            if(!payload)goto done;
            const esp_err_t sent=send_sse_event(req,"outputs",payload);
            cJSON_free(payload);
            if(sent!=ESP_OK)goto done;
            ctx->outputs=outputs;ctx->outputs_sent=true;
        }
        bool dropped = false;
        size_t count = skac_console_get_since(&cursor, lines, SKAC_CONSOLE_READ_BATCH, &dropped);
        if (dropped && send_sse_event(req, "notice", "Some older log lines were dropped from the in-memory backlog.") != ESP_OK) {
            break;
        }
        for (size_t i = 0; i < count; i++) {
            char *record=ctx->record;snprintf(record,sizeof(ctx->record),"{\"seq\":%llu,\"uptime_ms\":%llu,\"text\":\"%s\"}",(unsigned long long)lines[i].seq,(unsigned long long)lines[i].monotonic_ms,lines[i].text);
            if (send_sse_event(req, "log", record) != ESP_OK) {
                goto done;
            }
            if (!console_stream_is_owner(generation)) {
                goto done;
            }
        }

        TickType_t now = xTaskGetTickCount();
        if ((now - last_heartbeat) >= pdMS_TO_TICKS(5000)) {
            if (httpd_resp_send_chunk(req, ": keep-alive\n\n", 14) != ESP_OK) {
                break;
            }
            last_heartbeat = now;
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }

    if (!console_stream_is_owner(generation)) {
        send_sse_event(req, "replaced", "This console was replaced by a newer viewer.");
    }

done:
    httpd_resp_send_chunk(req, NULL, 0);
    if (httpd_req_async_handler_complete(req) != ESP_OK) {
        ESP_LOGW("web", "console async request cleanup failed");
    }
    free(ctx);
    portENTER_CRITICAL(&s_console_stream_lock);
    --s_console_stream_active;
    portEXIT_CRITICAL(&s_console_stream_lock);
    skac_resources_task_exit();
    vTaskDelete(NULL);
}

static esp_err_t begin_console_stream(void *context)
{
    httpd_req_t *req=context;
    httpd_req_t *async_req = NULL;
    esp_err_t err = httpd_req_async_handler_begin(req, &async_req);
    if (err != ESP_OK || !async_req) {
        return send_error(req,"Could not start diagnostic stream");
    }

    console_stream_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) {
        httpd_req_async_handler_complete(async_req);
        return send_error(req,"Could not start diagnostic stream");
    }

    portENTER_CRITICAL(&s_console_stream_lock);
    ctx->generation = ++s_console_stream_generation;
    ++s_console_stream_active;
    portEXIT_CRITICAL(&s_console_stream_lock);
    ctx->req = async_req;

    if (xTaskCreate(console_stream_task, "console_sse", 4096, ctx, 5, NULL) != pdPASS) {
        portENTER_CRITICAL(&s_console_stream_lock);
        --s_console_stream_active;
        portEXIT_CRITICAL(&s_console_stream_lock);
        free(ctx);
        httpd_req_async_handler_complete(async_req);
        return send_error(req,"Could not start diagnostic stream");
    }

    return ESP_OK;
}

static esp_err_t handle_console_stream(httpd_req_t *req)
{
    const esp_err_t result=web_setup_stream_admit(touch_manager_setup_busy(),begin_console_stream,req);
    if(result==ESP_ERR_INVALID_STATE){
        // A finite valid SSE response lets EventSource reconnect after setup,
        // including viewers in another tab. No async worker is allocated.
        httpd_resp_set_type(req,"text/event-stream");
        httpd_resp_set_hdr(req,"Cache-Control","no-cache");
        return httpd_resp_sendstr(req,"retry: 5000\n\n");
    }
    return result;
}

#else
static void console_stream_close_all(void){}
static bool console_stream_quiesce(void){return true;}
#endif
typedef struct {const char *first;const char *second;bool pairing;} setup_start_context_t;
static bool quiesce_setup_callback(void *context)
{
    (void)context;
    return console_stream_quiesce();
}
static esp_err_t start_setup_callback(void *context)
{
    setup_start_context_t *setup=context;
    return setup->pairing ? touch_manager_pair(setup->first) : touch_manager_login(setup->first,setup->second);
}
#ifndef SKAC_HTTP_HOST_TEST
typedef struct {httpd_req_t *req;bool started;char *buffer;size_t used;} access_stream_t;
static bool flush_access_chunk(access_stream_t *s){if(!s->used)return true;s->started=true;if(httpd_resp_send_chunk(s->req,s->buffer,s->used)!=ESP_OK)return false;s->used=0;return true;}
static bool stream_access_chunk(const char *data,size_t size,void *ctx){access_stream_t *s=ctx;while(size){size_t n=1024-s->used;if(n>size)n=size;memcpy(s->buffer+s->used,data,n);s->used+=n;data+=n;size-=n;if(s->used==1024&&!flush_access_chunk(s))return false;}return true;}
static esp_err_t stream_access_locked(httpd_req_t *req,bool config_only){access_stream_t stream={.req=req,.buffer=malloc(1024)};if(!stream.buffer)return send_error(req,"Not enough memory to read settings");httpd_resp_set_type(req,"application/json");const bool ok=access_view_write(stream_access_chunk,&stream,config_only)&&flush_access_chunk(&stream);free(stream.buffer);if(!ok){ESP_LOGW("web","access view failed: free_heap=%u largest_block=%u",(unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));return stream.started?ESP_FAIL:send_error(req,"Not enough memory to read access configuration; close other clients and retry");}return httpd_resp_send_chunk(req,NULL,0);}
// Heavy reads hold the TLS gate while streaming, so an HTTPS handshake never
// overlaps them; an action waits for the read (~1 s) instead of failing on heap.
// ponytail: a stalled LAN client can delay HTTPS actions up to the send timeout per chunk.
static esp_err_t stream_access(httpd_req_t *req,bool config_only){if(!access_tls_acquire(0))return send_error_status(req,"503 Service Unavailable",TLS_BUSY_READ);const esp_err_t result=stream_access_locked(req,config_only);access_tls_release();return result;}
// Event refresh without the configuration capture (resource plan S1a).
static esp_err_t stream_live(httpd_req_t *req){access_stream_t stream={.req=req,.buffer=malloc(1024)};if(!stream.buffer)return send_error(req,"Not enough memory to read access status");httpd_resp_set_type(req,"application/json");const bool ok=access_view_live_write(stream_access_chunk,&stream)&&flush_access_chunk(&stream);free(stream.buffer);if(!ok)return stream.started?ESP_FAIL:send_error(req,"Access status unavailable; retry");return httpd_resp_send_chunk(req,NULL,0);}
static esp_err_t stream_status(httpd_req_t *req){access_stream_t stream={.req=req,.buffer=malloc(1024)};if(!stream.buffer)return send_error(req,"Not enough memory to read access status");httpd_resp_set_type(req,"application/json");const bool ok=access_manager_status_write(stream_access_chunk,&stream)&&flush_access_chunk(&stream);free(stream.buffer);if(!ok)return stream.started?ESP_FAIL:send_error(req,"Access status unavailable");return httpd_resp_send_chunk(req,NULL,0);}
static bool stream_backup_chunk(void *ctx,const uint8_t *data,size_t size){return stream_access_chunk((const char *)data,size,ctx);}
static esp_err_t export_compact_backup_locked(httpd_req_t *req){access_stream_t stream={.req=req,.buffer=malloc(1024)};if(!stream.buffer)return send_error(req,"Not enough memory to export settings");httpd_resp_set_type(req,"application/octet-stream");httpd_resp_set_hdr(req,"Content-Disposition","attachment; filename=access-configuration.skac");size_t written=0;const bool ok=access_view_backup_write(stream_backup_chunk,&stream,&written)&&flush_access_chunk(&stream);free(stream.buffer);if(!ok)return stream.started?ESP_FAIL:send_error(req,"Not enough memory to export settings; close other clients and retry");return httpd_resp_send_chunk(req,NULL,0);}
static esp_err_t export_compact_backup(httpd_req_t *req){if(!access_tls_acquire(0))return send_error_status(req,"503 Service Unavailable",TLS_BUSY_READ);const esp_err_t result=export_compact_backup_locked(req);access_tls_release();return result;}
typedef struct {httpd_req_t *req;int64_t deadline;} restore_stream_t;
static bool read_backup_chunk(void *ctx,uint8_t *data,size_t size){restore_stream_t *stream=ctx;while(size){if(esp_timer_get_time()>stream->deadline)return false;const int n=httpd_req_recv(stream->req,(char *)data,size);if(n<=0)return false;data+=n;size-=(size_t)n;}return true;}
static esp_err_t restore_compact_backup(httpd_req_t *req,bool validate_only){
 if(access_tls_busy())return send_error_status(req,"503 Service Unavailable",TLS_BUSY_ERROR);
 if(!valid_write_type(req,"application/octet-stream")||req->content_len==0||req->content_len>ACCESS_PERSIST_MAX)return send_error(req,"Select a compatible .skac access backup (maximum 24 KiB)");
 char match[16]={0};if(httpd_req_get_hdr_value_str(req,"If-Match",match,sizeof(match))!=ESP_OK)return send_error(req,"Refresh access configuration before restoring");char *number=match;if(match[0]=='\"'){const size_t n=strlen(match);if(n<3||match[n-1]!='\"')return send_error(req,"Invalid configuration revision");match[n-1]=0;number++;}char *end=NULL;const unsigned long long revision=strtoull(number,&end,10);if(!number[0]||*end||revision>UINT32_MAX)return send_error(req,"Invalid configuration revision");
 restore_stream_t stream={.req=req,.deadline=esp_timer_get_time()+15000000};const char *error=NULL;const esp_err_t result=access_manager_restore_stream(read_backup_chunk,&stream,req->content_len,(uint32_t)revision,validate_only,&error);if(result!=ESP_OK)return send_error(req,error?error:"Backup validation failed; settings were not changed");send_json(req,validate_only?"{\"ok\":true,\"validated\":true,\"changed\":false}":"{\"ok\":true,\"restored\":true}");return ESP_OK;
}
static void update_reboot(void *arg){(void)arg;ulTaskNotifyTake(pdTRUE,portMAX_DELAY);vTaskDelay(pdMS_TO_TICKS(1200));esp_restart();}
static esp_err_t upload_firmware(httpd_req_t *req)
{
    if(!valid_write_type(req,"application/octet-stream"))return send_error(req,"Use a same-origin binary firmware upload");
    const esp_partition_t *next=esp_ota_get_next_update_partition(NULL),*running=esp_ota_get_running_partition();
    const size_t prefix_size=sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t);
    if(!next||!running||req->content_len<prefix_size||req->content_len>next->size)return send_error(req,"Image does not fit this device's OTA layout");
    uint8_t buffer[1024];size_t have=0;const int64_t deadline=esp_timer_get_time()+120000000;
    while(have<prefix_size){const int got=httpd_req_recv(req,(char *)buffer+have,prefix_size-have);if(got<=0||esp_timer_get_time()>deadline)return send_error(req,"Firmware upload interrupted");have+=(size_t)got;}
    esp_image_header_t header,current;esp_app_desc_t description;
    memcpy(&header,buffer,sizeof(header));memcpy(&description,buffer+sizeof(header)+sizeof(esp_image_segment_header_t),sizeof(description));
    const char *layout="+4m-dev-v2";
    if(esp_partition_read(running,0,&current,sizeof(current))!=ESP_OK||header.magic!=ESP_IMAGE_HEADER_MAGIC||header.chip_id!=current.chip_id||description.magic_word!=ESP_APP_DESC_MAGIC_WORD||!memchr(description.project_name,0,sizeof(description.project_name))||strcmp(description.project_name,"skac")||!memchr(description.version,0,sizeof(description.version))||strlen(description.version)<strlen(layout)||strcmp(description.version+strlen(description.version)-strlen(layout),layout))return send_error(req,"Select an SKAC application image for this chip and 4m-dev-v2 layout");
    TaskHandle_t reboot=NULL;
    if(xTaskCreate(update_reboot,"update-reboot",2048,NULL,3,&reboot)!=pdPASS)return send_error(req,"Not enough memory to schedule restart; update has not started. Retry after closing other clients.");
    if(access_manager_pause_outputs(true)!=ESP_OK){vTaskDelete(reboot);return send_error(req,"Could not safely stop outputs for the update");}
    (void)access_history_flush();
    skac_console_emit(SKAC_DIAG_OTA_STARTED,(uint64_t)esp_timer_get_time()/1000);
    ota_upload_session_t *session=NULL;esp_err_t result=ota_manager_upload_begin(req->content_len,&session);
    if(result!=ESP_OK){skac_console_emit(SKAC_DIAG_OTA_FAILED,(uint64_t)esp_timer_get_time()/1000);vTaskDelete(reboot);access_manager_pause_outputs(false);return send_error(req,"Could not prepare inactive OTA slot");}
    result=ota_manager_upload_write(session,buffer,have);size_t received=have;
    while(result==ESP_OK&&received<req->content_len){size_t wanted=req->content_len-received;if(wanted>sizeof(buffer))wanted=sizeof(buffer);const int got=httpd_req_recv(req,(char *)buffer,wanted);
        if(got<=0||esp_timer_get_time()>deadline){result=ESP_FAIL;break;}
        result=ota_manager_upload_write(session,buffer,(size_t)got);received+=(size_t)got;
    }
    if(result!=ESP_OK){ota_manager_upload_abort(session);skac_console_emit(SKAC_DIAG_OTA_FAILED,(uint64_t)esp_timer_get_time()/1000);vTaskDelete(reboot);access_manager_pause_outputs(false);return send_error(req,"Upload failed; current firmware remains selected");}
    result=ota_manager_upload_finish(session);
    if(result!=ESP_OK){skac_console_emit(SKAC_DIAG_OTA_FAILED,(uint64_t)esp_timer_get_time()/1000);vTaskDelete(reboot);access_manager_pause_outputs(false);return send_error(req,"Image validation failed; current firmware remains selected");}
    skac_console_emit(SKAC_DIAG_OTA_STAGED,(uint64_t)esp_timer_get_time()/1000);
    send_json(req,"{\"ok\":true,\"restarting\":true}");
    xTaskNotifyGive(reboot);
    return ESP_OK;
}
#endif
static esp_err_t handle(httpd_req_t *req)
{
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(req,"X-Frame-Options","DENY"); // no other site may frame the UI and steer clicks
    if (!strncmp(req->uri,"/api/",5) && !host_allowed(req)) {
        httpd_resp_set_status(req,"403 Forbidden");
        return httpd_resp_sendstr(req,"Unknown host name. Open the controller by its IP address, or add this name under System → Wi-Fi & AP.");
    }
    if (auth_manager_status()!=ESP_OK) { send_auth_challenge(req); return ESP_OK; }
    const bool enabled=auth_manager_is_enabled();
    if (enabled && !authenticate(req)) return ESP_OK;
    if (req->method==HTTP_GET && !strcmp(req->uri,"/")) {
        httpd_resp_set_type(req,"text/html");
        httpd_resp_set_hdr(req,"Content-Encoding","gzip");
        return httpd_resp_send(req,(const char *)index_html_gz_start,index_html_gz_end-index_html_gz_start);
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/wifi-handoff")) {
        httpd_resp_set_type(req,"text/html");
        return httpd_resp_send(req,(const char *)handoff_html_start,handoff_html_end-handoff_html_start);
    }
#ifndef SKAC_HTTP_HOST_TEST
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/console/stream"))return handle_console_stream(req);
    if(req->method==HTTP_POST&&!strcmp(req->uri,"/api/system/update"))return upload_firmware(req);
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/access/backup"))return export_compact_backup(req);
    if(req->method==HTTP_POST&&!strcmp(req->uri,"/api/access/backup"))return restore_compact_backup(req,false);
    if(req->method==HTTP_POST&&!strcmp(req->uri,"/api/access/backup/validate"))return restore_compact_backup(req,true);
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/system")){
        const esp_partition_t *running=esp_ota_get_running_partition(),*next=esp_ota_get_next_update_partition(NULL);cJSON *o=cJSON_CreateObject();
        esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;if(running)esp_ota_get_state_partition(running,&state);cJSON_AddNumberToObject(o,"ota_state",(double)state);
        char elf_id[2 * sizeof(esp_app_get_description()->app_elf_sha256) + 1];
        const uint8_t *digest = esp_app_get_description()->app_elf_sha256;
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < sizeof(esp_app_get_description()->app_elf_sha256); ++i) {
            elf_id[2 * i] = hex[digest[i] >> 4];
            elf_id[2 * i + 1] = hex[digest[i] & 15];
        }
        elf_id[sizeof(elf_id) - 1] = 0;
        cJSON_AddStringToObject(o, "app_elf_sha256", elf_id);
        cJSON_AddStringToObject(o, "target", CONFIG_IDF_TARGET);
        cJSON_AddStringToObject(o,"version",esp_app_get_description()->version);cJSON_AddStringToObject(o,"layout","4m-dev-v2");cJSON_AddNumberToObject(o,"running_offset",running?running->address:0);cJSON_AddNumberToObject(o,"ota_capacity",next?next->size:0);
        // Diagnostic only: omitted rather than failing the firmware view when memory is short.
        char *resources=malloc(1536);if(resources&&skac_resources_write_json(resources,1536))cJSON_AddRawToObject(o,"resources",resources);free(resources);
        send_cjson(req,o);return ESP_OK;
    }
#endif
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/status")) {
        cJSON *o=cJSON_CreateObject();
        if (!o) return ESP_ERR_NO_MEM;
        cJSON_AddBoolToObject(o,"auth_enabled",enabled);
        cJSON_AddBoolToObject(o,"ap",wifi_ap_is_active());
        cJSON_AddStringToObject(o,"wifi",wifi_status_str(wifi_get_status()));
        char ip[16]={0}; wifi_get_sta_ip(ip,sizeof(ip)); cJSON_AddStringToObject(o,"ip",ip);
        send_cjson(req,o); return ESP_OK;
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/wifi/config")) {
        cJSON *o=wifi_config_export(WIFI_EXPORT_VIEW_FE);
        if (!o) return send_error(req,"Configuration unavailable");
        // The board's own local time under the applied rule; only httpd
        // changes TZ, so this read cannot race a rule update.
        const time_t now=time(NULL);
        char local[40]="";struct tm tm;
        if(now>=ACCESS_WALL_TIME_MIN_SEC && access_manager_timezone_applied() && localtime_r(&now,&tm))strftime(local,sizeof(local),"%Y-%m-%d %H:%M %Z",&tm);
        if(!cJSON_AddStringToObject(o,"local_time",local) ||
           !cJSON_AddNumberToObject(o,"synced_ago_s",wifi_ntp_synced_ago_s())) {
            cJSON_Delete(o);return send_error(req,"Configuration unavailable");
        }
        send_cjson(req,o); return ESP_OK;
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/wifi/scan"))
        return start_wifi_scan(req);
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/ap/config")) {
        cJSON *o=wifi_ap_config_export();
        if (!o) return send_error(req,"Access point settings unavailable");
        send_cjson(req,o); return ESP_OK;
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/auth/config")) {
        cJSON *o=auth_manager_config_export();
        if (!o) return send_error(req,"Authentication settings unavailable");
        send_cjson(req,o); return ESP_OK;
    }
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/access/config")){
#ifndef SKAC_HTTP_HOST_TEST
        return stream_access(req,true);
#endif
        cJSON *o=access_manager_config_export();if(!o)return send_error(req,"Access configuration unavailable");send_cjson(req,o);return ESP_OK;}
#ifndef SKAC_HTTP_HOST_TEST
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/access/live"))return stream_live(req);
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/access/status"))return stream_status(req);
#endif
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/access")) {
#ifndef SKAC_HTTP_HOST_TEST
        return stream_access(req,false);
#else
        cJSON *o=access_manager_export();if(!o)return send_error(req,"Local access configuration unavailable");send_cjson(req,o);return ESP_OK;
#endif
    }
    if(!strcmp(req->uri,"/api/actions/details"))return action_details_request(req);
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/mqtt/config")) {
        cJSON *o=mqtt_config_export(MQTT_EXPORT_VIEW_FE);if(!o)return send_error(req,"MQTT configuration unavailable");
        cJSON_AddStringToObject(o,"status",mqtt_status_str(mqtt_get_status()));send_cjson(req,o);return ESP_OK;
    }
#ifndef SKAC_HTTP_HOST_TEST
    if(req->method==HTTP_GET&&!strcmp(req->uri,"/api/settings/export")){cJSON *o=device_backup_export_references();if(!o)return send_error(req,"Settings export unavailable");send_cjson(req,o);return ESP_OK;}
    if(req->method==HTTP_GET&&!strncmp(req->uri,"/api/history",12)&&(req->uri[12]==0||req->uri[12]=='?')){
        char query[128]={0},value[32]={0};uint64_t keypad=0;unsigned offset=0;
        if(httpd_req_get_url_query_str(req,query,sizeof(query))==ESP_OK){
            if(httpd_query_key_value(query,"device",value,sizeof(value))==ESP_OK){char *end=NULL;if(strlen(value)!=12)return send_error(req,"Invalid history device filter");keypad=strtoull(value,&end,16);if(!keypad||*end)return send_error(req,"Invalid history device filter");}
            if(httpd_query_key_value(query,"offset",value,sizeof(value))==ESP_OK){char *end=NULL;unsigned long n=strtoul(value,&end,10);if(*end||n>128)return send_error(req,"Invalid history page");offset=(unsigned)n;}
        }
        if(!access_tls_acquire(0))return send_error_status(req,"503 Service Unavailable",TLS_BUSY_READ);
        access_stream_t stream={.req=req,.buffer=malloc(1024)};if(!stream.buffer){access_tls_release();return send_error(req,"Not enough memory to read history");}
        httpd_resp_set_type(req,"application/json");
        const bool ok=access_history_write_page(keypad,offset,stream_access_chunk,&stream)&&flush_access_chunk(&stream);free(stream.buffer);access_tls_release();
        if(!ok)return stream.started?ESP_FAIL:send_error(req,"History unavailable");
        return httpd_resp_send_chunk(req,NULL,0);
    }
#endif
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/keypad")) {
        // ~8 KB cJSON tree: serialized with TLS like the other heavy reads (ADR-040).
        // ponytail: stream the keypad snapshot if it must stay readable during HTTPS actions.
        if(!access_tls_acquire(0))return send_error_status(req,"503 Service Unavailable",TLS_BUSY_READ);
        send_cjson(req,touch_manager_export());access_tls_release();return ESP_OK;
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/keypad/progress")) {
        send_cjson(req,touch_manager_export_progress()); return ESP_OK;
    }
    if (req->method!=HTTP_POST || !valid_write(req)) return send_error(req,"Invalid request");
    if((!strcmp(req->uri,"/api/access")||!strcmp(req->uri,"/api/settings/restore"))&&access_tls_busy())
        return send_error_status(req,"503 Service Unavailable",TLS_BUSY_ERROR);
    char small_body[512]={0};char *body=small_body;size_t capacity=sizeof(small_body);
    bool oversized_http_candidate=false;
    const bool access_edit=!strcmp(req->uri,"/api/access");
    const bool http_action_marker=access_edit&&is_http_action_request(req);
    if((!strcmp(req->uri,"/api/access")||!strcmp(req->uri,"/api/settings/restore"))&&req->content_len>=sizeof(small_body)){
        if(req->content_len>=ACCESS_HTTP_JSON_MAX){
            const size_t http_action_body_max=20u*1024u;
            if(strcmp(req->uri,"/api/access")||!http_action_marker||req->content_len>=http_action_body_max)return send_error(req,"JSON settings exceed this chip's memory limit; restore a compact .skac backup instead");
            oversized_http_candidate=true;
        }
        capacity=req->content_len+1;body=calloc(1,capacity);if(!body)return send_error(req,"Not enough memory for this configuration");
    }
    if(read_body(req,body,capacity)!=ESP_OK){mbedtls_platform_zeroize(body,capacity);if(body!=small_body)free(body);return send_error(req,"Invalid body size");}
    const bool nul_escape=access_edit&&(memchr(body,0,req->content_len)||contains_json_nul_escape(body));
    cJSON *o=nul_escape?NULL:cJSON_Parse(body);mbedtls_platform_zeroize(body,capacity);if(body!=small_body)free(body);
    if(nul_escape)return send_error(req,"HTTP action fields cannot contain escaped NUL bytes");
    if (!cJSON_IsObject(o)) { wipe_json(o); return send_error(req,"Invalid JSON object"); }
    if(oversized_http_candidate){
        cJSON *operation=cJSON_GetObjectItemCaseSensitive(o,"op"),*kind=cJSON_GetObjectItemCaseSensitive(o,"kind");
        if(!cJSON_IsString(operation)||strcmp(operation->valuestring,"action")||!cJSON_IsString(kind)||strcmp(kind->valuestring,"http")){wipe_json(o);return send_error(req,"Large settings requests are accepted only for HTTP action saves");}
    }
    esp_err_t result=ESP_ERR_INVALID_ARG;
    bool handoff=false;
    if (!strcmp(req->uri,"/api/actions/test")) {
        const char *error=NULL;cJSON *feedback=NULL;
        result=access_manager_test_action(o,&feedback,&error);
        wipe_json(o);
        if(result!=ESP_OK){cJSON_Delete(feedback);return send_error(req,error?error:"Action test was not executed");}
        send_cjson(req,feedback);return ESP_OK;
    } else if (!strcmp(req->uri,"/api/access")) {
        const char *error=NULL;result=access_manager_edit(o,&error);
        if(result!=ESP_OK){wipe_json(o);return send_error(req,error?error:"Could not save access configuration");}
#ifndef SKAC_HTTP_HOST_TEST
    } else if (!strcmp(req->uri,"/api/settings/restore")) {
        const char *error=NULL;result=device_backup_restore(o,&error);if(result!=ESP_OK){wipe_json(o);return send_error(req,error?error:"Settings restore rejected");}
    } else if (!strcmp(req->uri,"/api/history")) {
        const cJSON *operation=cJSON_GetObjectItemCaseSensitive(o,"op"),*retention=cJSON_GetObjectItemCaseSensitive(o,"retention"),*device=cJSON_GetObjectItemCaseSensitive(o,"keypad");
        if(cJSON_IsString(operation)&&!strcmp(operation->valuestring,"clear")){
            uint64_t id=0;if(device&&(!cJSON_IsString(device)||!access_device_id(device->valuestring,&id))){wipe_json(o);return send_error(req,"Invalid keypad history filter");}result=access_history_clear(id);
        }else if(cJSON_IsString(operation)&&!strcmp(operation->valuestring,"retention")&&cJSON_IsNumber(retention)&&(retention->valuedouble==32||retention->valuedouble==64||retention->valuedouble==128))result=access_history_configure((unsigned)retention->valuedouble);
#endif
    } else if (!strcmp(req->uri,"/api/mqtt/config")) {
        cJSON *on=cJSON_GetObjectItemCaseSensitive(o,"enabled"),*host=cJSON_GetObjectItemCaseSensitive(o,"host"),*port=cJSON_GetObjectItemCaseSensitive(o,"port"),*user=cJSON_GetObjectItemCaseSensitive(o,"username"),*pass=cJSON_GetObjectItemCaseSensitive(o,"password"),*tls=cJSON_GetObjectItemCaseSensitive(o,"tls");
        if(!cJSON_IsBool(on)){wipe_json(o);return send_error(req,"Choose whether MQTT is enabled");}
        if(!cJSON_IsTrue(on)&&!host){result=mqtt_disconnect();}
        else {
            if(!cJSON_IsString(host)||(cJSON_IsTrue(on)&&!host->valuestring[0])||strlen(host->valuestring)>=128||strstr(host->valuestring,"://")||!cJSON_IsString(user)||strlen(user->valuestring)>=64||!cJSON_IsNumber(port)||port->valuedouble<1||port->valuedouble>65535||(double)(uint32_t)port->valuedouble!=port->valuedouble||!cJSON_IsBool(tls)||(pass&&(!cJSON_IsString(pass)||strlen(pass->valuestring)>=64))){wipe_json(o);return send_error(req,"Check broker hostname, port, username and password");}
            result=mqtt_configure_api(host->valuestring,(uint32_t)port->valuedouble,user->valuestring,pass?pass->valuestring:"",cJSON_IsTrue(tls),pass!=NULL,cJSON_IsTrue(on));
            if(result==ESP_ERR_INVALID_STATE){wipe_json(o);return send_error(req,"The broker changed. Enter the MQTT password again.");}
        }
    } else if (!strcmp(req->uri,"/api/keypad/account")) {
        cJSON *email=cJSON_GetObjectItemCaseSensitive(o,"email"), *password=cJSON_GetObjectItemCaseSensitive(o,"password");
        if (!cJSON_IsString(email) || !cJSON_IsString(password) || !email->valuestring[0] || !password->valuestring[0] ||
            strlen(email->valuestring)>128 || strlen(password->valuestring)>128) {
            wipe_json(o); return send_error(req,"Enter your SwitchBot email and password (maximum 128 UTF-8 bytes each)");
        }
        setup_start_context_t setup={.first=email->valuestring,.second=password->valuestring};
        result=web_setup_run_after_quiesce(quiesce_setup_callback,start_setup_callback,&setup);
        if (result==ESP_ERR_TIMEOUT) {
            wipe_json(o); return send_error(req,"Diagnostic stream is still closing. Wait a few seconds and retry sign-in.");
        }
        if (result!=ESP_OK) {
            wipe_json(o); return send_error(req,"Connect this controller to Wi-Fi and wait for BLE or any ongoing setup operation before signing in");
        }
    } else if (!strcmp(req->uri,"/api/keypad/logout")) {
        result=touch_manager_logout();
    } else if (!strcmp(req->uri,"/api/keypad/remove")) {
        const cJSON *address=cJSON_GetObjectItemCaseSensitive(o,"device_id"),
                    *generation=cJSON_GetObjectItemCaseSensitive(o,"generation");
        if(!cJSON_IsString(address) || !cJSON_IsNumber(generation) ||
           generation->valuedouble<1 || generation->valuedouble>UINT32_MAX ||
           generation->valuedouble!=(double)(uint32_t)generation->valuedouble) {
            wipe_json(o);return send_error(req,"Choose an associated keypad and refresh its current details");
        }
        result=touch_manager_remove(address->valuestring,(uint32_t)generation->valuedouble);
        if(result!=ESP_OK) {
            wipe_json(o);return send_error(req,"Could not finish removing this keypad. Refresh and retry after setup or firmware update finishes; its action assignments may already have been cleared.");
        }
    } else if (!strcmp(req->uri,"/api/ap/config")) {
        cJSON *on=cJSON_GetObjectItemCaseSensitive(o,"enabled"), *ssid=cJSON_GetObjectItemCaseSensitive(o,"ssid"),
              *pass=cJSON_GetObjectItemCaseSensitive(o,"password"), *confirm=cJSON_GetObjectItemCaseSensitive(o,"password_confirmation");
        if (!cJSON_IsBool(on) || !cJSON_IsString(ssid) || !ssid->valuestring[0] || strlen(ssid->valuestring)>32 ||
            (pass && (!cJSON_IsString(pass) || (strlen(pass->valuestring)!=0 && strlen(pass->valuestring)<8) ||
                strlen(pass->valuestring)>63 || !cJSON_IsString(confirm) || strcmp(pass->valuestring,confirm->valuestring)))) {
            wipe_json(o); return send_error(req,"Use an AP name of 1–32 bytes and matching passwords of 8–63 bytes, or explicitly choose an open AP");
        }
        wifi_ap_settings_t settings={0}; wifi_ap_load_config(&settings);
        settings.enabled=cJSON_IsTrue(on); strlcpy(settings.ssid,ssid->valuestring,sizeof(settings.ssid));
        if (pass) strlcpy(settings.password,pass->valuestring,sizeof(settings.password));
        result=wifi_ap_save_config(&settings);
        const bool start_ap=result==ESP_OK && (settings.enabled || wifi_ap_is_active());
        mbedtls_platform_zeroize(&settings,sizeof(settings));
        if (start_ap && wifi_start_ap()!=ESP_OK) {
            wipe_json(o);return send_error(req,"AP settings saved, but the setup AP could not start. Try starting it again.");
        }
    } else if (!strcmp(req->uri,"/api/ap/start")) {
        result=ESP_OK;
        if (!wifi_ap_is_active() && wifi_start_ap()!=ESP_OK) {
            wipe_json(o);return send_error(req,"Could not start the setup AP. Try again.");
        }
    } else if (!strcmp(req->uri,"/api/ap/stop")) {
        char ip[16];
        if (!wifi_get_sta_ip(ip,sizeof(ip))) { wipe_json(o); return send_error(req,"Connect to Wi-Fi before stopping the setup AP"); }
        wifi_stop_ap(); result=ESP_OK;
    } else if (!strcmp(req->uri,"/api/wifi/config") && cJSON_GetObjectItemCaseSensitive(o,"web_host")) {
        const cJSON *name=cJSON_GetObjectItemCaseSensitive(o,"web_host");
        result=cJSON_IsString(name) && cJSON_GetArraySize(o)==1 ? wifi_web_host_save(name->valuestring) : ESP_ERR_INVALID_ARG;
        if (result!=ESP_OK) {
            wipe_json(o);
            return send_error(req,result==ESP_ERR_INVALID_ARG?
                "Enter a hostname or IPv4 address of up to 63 characters, or leave the field empty.":"Could not save the web address. Try again.");
        }
    } else if (!strcmp(req->uri,"/api/wifi/config")) {
        const cJSON *server=cJSON_GetObjectItemCaseSensitive(o,"ntp_server"),
                    *timezone=cJSON_GetObjectItemCaseSensitive(o,"timezone"),
                    *timezone_name=cJSON_GetObjectItemCaseSensitive(o,"timezone_name");
        // Check the whole request before saving any of it.
        if(timezone && (!cJSON_IsString(timezone) || !wifi_timezone_valid(timezone->valuestring) ||
                        (timezone_name && !cJSON_IsString(timezone_name)))) {
            wipe_json(o);
            return send_error(req,"Choose a time zone, or enter a valid POSIX rule.");
        }
        result=cJSON_IsString(server)?wifi_ntp_save(server->valuestring):ESP_ERR_INVALID_ARG;
        if(result!=ESP_OK) {
            wipe_json(o);
            return send_error(req,result==ESP_ERR_INVALID_ARG?
                "Enter a valid NTP hostname or IPv4 address":"Could not save the NTP server. Try again.");
        }
        if(timezone && (result=wifi_timezone_save(timezone->valuestring,timezone_name?timezone_name->valuestring:""))!=ESP_OK) {
            wipe_json(o);
            return send_error(req,result==ESP_ERR_INVALID_ARG?
                "Choose a time zone, or enter a valid POSIX rule.":"Could not save the time zone. Try again.");
        }
        if(timezone && !access_manager_set_timezone(timezone->valuestring)) {
            wipe_json(o);
            return send_error(req,"Time zone saved but not applied. Restart the controller.");
        }
    } else if (!strcmp(req->uri,"/api/wifi/clear")) {
        result=wifi_clean_credentials();
        if (result==ESP_OK && !wifi_ap_is_active() && wifi_start_ap()!=ESP_OK) {
            wipe_json(o);return send_error(req,"Wi-Fi settings cleared, but the setup AP could not start.");
        }
    } else if (!strcmp(req->uri,"/api/ap/handoff/complete")) {
        wifi_complete_ap_handoff(); result=ESP_OK;
    } else if (!strcmp(req->uri,"/api/keypad/pair")) {
        cJSON *address=cJSON_GetObjectItemCaseSensitive(o,"device_id");
        if (!cJSON_IsString(address)) {
            wipe_json(o); return send_error(req,"Select a keypad from your account");
        }
        setup_start_context_t setup={.first=address->valuestring,.pairing=true};
        result=web_setup_run_after_quiesce(quiesce_setup_callback,start_setup_callback,&setup);
        if (result==ESP_ERR_TIMEOUT) {
            wipe_json(o); return send_error(req,"Diagnostic stream is still closing. Wait a few seconds and retry association.");
        }
        if (result!=ESP_OK) {
            wipe_json(o); return send_error(req,"Connect Wi-Fi, finish a fresh scan and select your nearby Touch; association may already be running");
        }
    } else if (!strcmp(req->uri,"/api/keypad/scan")) {
        result=touch_manager_scan();
    } else if (!strcmp(req->uri,"/api/auth/config")) {
        cJSON *on=cJSON_GetObjectItemCaseSensitive(o,"enabled");
        cJSON *pass=cJSON_GetObjectItemCaseSensitive(o,"password");
        cJSON *confirm=cJSON_GetObjectItemCaseSensitive(o,"password_confirmation");
        if (!cJSON_IsBool(on)) {
            wipe_json(o); return send_error(req,"Choose whether authentication is enabled");
        }
        if (pass && (!cJSON_IsString(pass) || strlen(pass->valuestring)==0 ||
            strlen(pass->valuestring)>AUTH_MANAGER_PASSWORD_MAX)) {
            wipe_json(o); return send_error(req,"Enter a password of at most 64 UTF-8 bytes");
        }
        if (pass && (!cJSON_IsString(confirm) || strcmp(pass->valuestring,confirm->valuestring))) {
            wipe_json(o); return send_error(req,"Passwords do not match; nothing was saved");
        }
        const char *error=NULL;
        result=auth_manager_config_update_from_json(o,&error);
        if (result!=ESP_OK && error) {
            wipe_json(o); return send_error(req,error);
        }
    } else if (!strcmp(req->uri,"/api/wifi/connect")) {
        cJSON *ssid=cJSON_GetObjectItemCaseSensitive(o,"ssid"), *pass=cJSON_GetObjectItemCaseSensitive(o,"password");
        if (cJSON_IsString(ssid) && strlen(ssid->valuestring)>0 && strlen(ssid->valuestring)<=32 &&
            (!pass || (cJSON_IsString(pass) && strlen(pass->valuestring)<=64))) {
            handoff=wifi_arm_ap_handoff();
            result=wifi_connect_api(ssid->valuestring,pass ? pass->valuestring : "",pass!=NULL);
        }
    }
    if(result==ESP_OK&&!strcmp(req->uri,"/api/auth/config"))console_stream_close_all();
    wipe_json(o);
    if (result!=ESP_OK) return send_error(req,"Settings rejected or storage unavailable");
    send_json(req,handoff ? "{\"ok\":true,\"handoff\":true}" : "{\"ok\":true}"); return ESP_OK;
}
// BBB captive-portal redirect. Administration still passes through handle().
static esp_err_t captive(httpd_req_t *req, httpd_err_code_t error)
{
    (void)error;
    if (wifi_ap_is_active() && req->method==HTTP_GET && strncmp(req->uri,"/api/",5)) {
        httpd_resp_set_status(req,"302 Found");
        httpd_resp_set_hdr(req,"Location","http://192.168.4.1/");
        return httpd_resp_sendstr(req,"");
    }
    httpd_resp_set_status(req,"404 Not Found");
    return httpd_resp_sendstr(req,"Not found");
}
esp_err_t web_manager_start(void)
{
#ifndef SKAC_HTTP_HOST_TEST
    s_console_boot=((uint64_t)esp_random()<<32)|esp_random();
#endif
    httpd_handle_t server=NULL;
    httpd_config_t config=HTTPD_DEFAULT_CONFIG(); config.stack_size=8192;
    config.max_open_sockets=4; config.lru_purge_enable=true; config.recv_wait_timeout=5; config.send_wait_timeout=5;
    config.max_uri_handlers=44;
    esp_err_t err=httpd_start(&server,&config); if (err!=ESP_OK) return err;
    static const char *get[]={"/","/wifi-handoff","/api/status","/api/wifi/config","/api/wifi/scan","/api/ap/config","/api/auth/config","/api/keypad","/api/keypad/progress","/api/access","/api/access/status","/api/history","/api/settings/export","/api/mqtt/config","/api/system","/api/console/stream","/api/access/config","/api/access/backup","/api/access/live"};
    static const char *post[]={"/api/access/backup","/api/access/backup/validate","/api/settings/restore","/api/history","/api/system/update","/api/access","/api/actions/test","/api/actions/details","/api/mqtt/config","/api/auth/config","/api/wifi/connect","/api/wifi/config","/api/wifi/clear","/api/keypad/scan","/api/keypad/pair","/api/keypad/account","/api/keypad/logout","/api/keypad/remove","/api/ap/handoff/complete","/api/ap/config","/api/ap/start","/api/ap/stop"};
    for (size_t i=0;i<sizeof(get)/sizeof(get[0]);++i) {
        httpd_uri_t route={.uri=get[i],.method=HTTP_GET,.handler=handle};
        err=httpd_register_uri_handler(server,&route); if (err!=ESP_OK) break;
    }
    for (size_t i=0;err==ESP_OK && i<sizeof(post)/sizeof(post[0]);++i) {
        httpd_uri_t route={.uri=post[i],.method=HTTP_POST,.handler=handle}; err=httpd_register_uri_handler(server,&route);
    }
    if (err==ESP_OK) err=httpd_register_err_handler(server,HTTPD_404_NOT_FOUND,captive);
    if (err!=ESP_OK) httpd_stop(server);
    return err;
}
