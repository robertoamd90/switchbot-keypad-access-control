// SPDX-License-Identifier: GPL-3.0-only
// Adapted from robertoamd90/blu-button-bridge at
// bf5822b2f4822e2722da7d9a2818482e5dfdd87b. See THIRD_PARTY_NOTICES.md.
// BBB HTTP helper/route structure retained; SKAC setup/Wi-Fi-only routes.
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "cJSON.h"
#include "mbedtls/base64.h"
#include "mbedtls/platform_util.h"
#include "auth_manager.h"
#include "wifi_manager.h"
#include "web_manager.h"
#include "touch_manager.h"
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");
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
    while (received < total) {
        int ret = httpd_req_recv(req, buf + received, total - received);
        if (ret <= 0) return ESP_FAIL;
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
    char *str = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    if (!str) { send_json(req, "{\"ok\":false,\"error\":\"json error\"}"); return; }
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
static bool valid_write(httpd_req_t *req)
{
    char type[48]={0}, origin[128]={0}, host[96]={0}, expected[104]={0};
    if (httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK ||
        strcmp(type,"application/json")) return false;
    if (httpd_req_get_hdr_value_len(req,"Origin")) {
        if (httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof(origin))!=ESP_OK ||
            httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host))!=ESP_OK) return false;
        snprintf(expected,sizeof(expected),"http://%s",host);
        if (strcmp(expected,origin)) return false;
    }
    return true; // no CORS/preflight allowance; JSON prevents cross-origin simple writes
}
static void wipe_json(cJSON *root)
{
    cJSON *item=NULL;
    cJSON_ArrayForEach(item,root) if (cJSON_IsString(item) && item->valuestring)
        mbedtls_platform_zeroize(item->valuestring,strlen(item->valuestring));
    cJSON_Delete(root);
}
static esp_err_t handle(httpd_req_t *req)
{
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    if (auth_manager_status()!=ESP_OK) { send_auth_challenge(req); return ESP_OK; }
    const bool enabled=auth_manager_is_enabled();
    if (enabled && !authenticate(req)) return ESP_OK;
    if (req->method==HTTP_GET && !strcmp(req->uri,"/")) {
        httpd_resp_set_type(req,"text/html");
        return httpd_resp_send(req,(const char *)index_html_start,index_html_end-index_html_start);
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/wifi-handoff")) {
        httpd_resp_set_type(req,"text/html");
        return httpd_resp_send(req,(const char *)handoff_html_start,handoff_html_end-handoff_html_start);
    }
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
        send_cjson(req,o); return ESP_OK;
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/auth/config")) {
        cJSON *o=auth_manager_config_export();
        if (!o) return send_error(req,"Authentication settings unavailable");
        send_cjson(req,o); return ESP_OK;
    }
    if (req->method==HTTP_GET && !strcmp(req->uri,"/api/keypad")) {
        cJSON *o=touch_manager_export();
        if (!o) return ESP_ERR_NO_MEM;
        send_cjson(req,o); return ESP_OK;
    }
    if (req->method!=HTTP_POST || !valid_write(req)) return send_error(req,"Invalid request");
    char body[512]={0};
    if (read_body(req,body,sizeof(body))!=ESP_OK) {
        mbedtls_platform_zeroize(body,sizeof(body)); return send_error(req,"Invalid body size");
    }
    cJSON *o=cJSON_Parse(body); mbedtls_platform_zeroize(body,sizeof(body));
    if (!cJSON_IsObject(o)) { wipe_json(o); return send_error(req,"Invalid JSON object"); }
    esp_err_t result=ESP_ERR_INVALID_ARG;
    bool handoff=false;
    if (!strcmp(req->uri,"/api/ap/handoff/complete")) {
        wifi_complete_ap_handoff(); result=ESP_OK;
    } else if (!strcmp(req->uri,"/api/keypad/pair")) {
        cJSON *address=cJSON_GetObjectItemCaseSensitive(o,"address"),
              *email=cJSON_GetObjectItemCaseSensitive(o,"email"),
              *password=cJSON_GetObjectItemCaseSensitive(o,"password"),
              *confirmed=cJSON_GetObjectItemCaseSensitive(o,"confirmed_touch");
        if (!cJSON_IsTrue(confirmed) || !cJSON_IsString(address) ||
            !cJSON_IsString(email) || !cJSON_IsString(password)) {
            wipe_json(o); return send_error(req,"Select your own Keypad Touch and confirm its model");
        }
        result=touch_manager_pair(address->valuestring,email->valuestring,password->valuestring);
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
    wipe_json(o);
    if (result!=ESP_OK) return send_error(req,"Settings rejected or storage unavailable");
    send_json(req,handoff ? "{\"ok\":true,\"handoff\":true}" : "{\"ok\":true}"); return ESP_OK;
}
esp_err_t web_manager_start(void)
{
    httpd_handle_t server=NULL;
    httpd_config_t config=HTTPD_DEFAULT_CONFIG(); config.stack_size=8192;
    config.max_open_sockets=4; config.recv_wait_timeout=5; config.send_wait_timeout=5;
    config.max_uri_handlers=12;
    esp_err_t err=httpd_start(&server,&config); if (err!=ESP_OK) return err;
    static const char *get[]={"/","/wifi-handoff","/api/status","/api/wifi/config","/api/auth/config","/api/keypad"};
    static const char *post[]={"/api/auth/config","/api/wifi/connect","/api/keypad/scan","/api/keypad/pair","/api/ap/handoff/complete"};
    for (size_t i=0;i<sizeof(get)/sizeof(get[0]);++i) {
        httpd_uri_t route={.uri=get[i],.method=HTTP_GET,.handler=handle};
        err=httpd_register_uri_handler(server,&route); if (err!=ESP_OK) break;
    }
    for (size_t i=0;err==ESP_OK && i<sizeof(post)/sizeof(post[0]);++i) {
        httpd_uri_t route={.uri=post[i],.method=HTTP_POST,.handler=handle}; err=httpd_register_uri_handler(server,&route);
    }
    if (err!=ESP_OK) httpd_stop(server);
    return err;
}
