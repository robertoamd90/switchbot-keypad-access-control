// SPDX-License-Identifier: GPL-3.0-only
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "auth_manager.h"
#include "wifi_manager.h"
#include "web_manager.h"
#include "cJSON.h"
#include "access_manager.h"
#include "access_settings.h"
#include "access_view.h"
#include "mqtt_manager.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
// Real handler/cJSON, mocked SDK/network/auth state. Not HTTP wire/Basic crypto,
// Wi-Fi, NVS or hardware proof. Actual base64/native APIs are compile-checked.
const uint8_t fake_html_start[] asm("_binary_index_html_gz_start")="html";
const uint8_t fake_html_end[] asm("_binary_index_html_gz_end")="";
const uint8_t handoff_start[] asm("_binary_wifi_handoff_html_start")="html";
const uint8_t handoff_end[] asm("_binary_wifi_handoff_html_end")="";
static httpd_uri_t routes[44];static size_t count;
static esp_err_t (*not_found)(httpd_req_t *,httpd_err_code_t);
esp_err_t httpd_register_err_handler(httpd_handle_t h,httpd_err_code_t e,esp_err_t (*handler)(httpd_req_t *,httpd_err_code_t)){(void)h;assert(e==HTTPD_404_NOT_FOUND);not_found=handler;return ESP_OK;}
cJSON *access_manager_config_export(void){return cJSON_CreateObject();}
cJSON *access_manager_export(void){return cJSON_CreateObject();}
static unsigned details_reads;static uint32_t details_id,details_revision;static bool details_ok=true;
skac_result_t access_view_action_details(uint32_t id,uint32_t revision,cJSON **details,const char **error)
{
    ++details_reads;details_id=id;details_revision=revision;
    if(!details_ok){*error="Configuration revision changed; reload actions and try again";return SKAC_CONFLICT;}
    *error=NULL;*details=cJSON_CreateObject();
    cJSON_AddNumberToObject(*details,"id",id);cJSON_AddNumberToObject(*details,"revision",revision);
    cJSON_AddStringToObject(*details,"auth_mode","bearer");cJSON_AddBoolToObject(*details,"token_configured",true);
    return SKAC_OK;
}
static unsigned access_edits;
static size_t edited_http_body_length;
static char edited_http_body[ACCESS_HTTP_BODY_MAX+1];
static char edited_http_url[ACCESS_HTTP_URL_MAX+1];
static char edited_http_headers[ACCESS_HTTP_HEADERS_MAX+1];
static bool tls_busy;
bool access_tls_busy(void){return tls_busy;}
bool access_tls_acquire(unsigned wait_ms){(void)wait_ms;return !tls_busy;}
void access_tls_release(void){}
esp_err_t access_manager_edit(const cJSON *o,const char **error)
{
    (void)error;
    ++access_edits;
    cJSON *kind=cJSON_GetObjectItemCaseSensitive(o,"kind");
    if(cJSON_IsString(kind)&&!strcmp(kind->valuestring,"http")){
        cJSON *body=cJSON_GetObjectItemCaseSensitive(o,"body");
        cJSON *url=cJSON_GetObjectItemCaseSensitive(o,"url"),*headers=cJSON_GetObjectItemCaseSensitive(o,"headers");
        assert(cJSON_IsString(url)&&cJSON_IsString(headers)&&cJSON_IsString(body));
        assert(strlen(url->valuestring)<=ACCESS_HTTP_URL_MAX&&strlen(headers->valuestring)<=ACCESS_HTTP_HEADERS_MAX);
        strcpy(edited_http_url,url->valuestring);strcpy(edited_http_headers,headers->valuestring);
        edited_http_body_length=strlen(body->valuestring);
        assert(edited_http_body_length<=ACCESS_HTTP_BODY_MAX);
        memcpy(edited_http_body,body->valuestring,edited_http_body_length+1);
    }
    return ESP_OK;
}
static unsigned manual_tests;
esp_err_t access_manager_test_action(const cJSON *o,cJSON **feedback,const char **error){
    (void)o;(void)error;++manual_tests;*feedback=cJSON_CreateObject();
    cJSON_AddBoolToObject(*feedback,"ok",true);cJSON_AddNumberToObject(*feedback,"outcome",1);return ESP_OK;
}
cJSON *mqtt_config_export(mqtt_export_view_t view){(void)view;return cJSON_CreateObject();}
mqtt_status_t mqtt_get_status(void){return MQTT_STATUS_NOT_CONFIG;}
const char *mqtt_status_str(mqtt_status_t status){(void)status;return "not config";}
esp_err_t mqtt_disconnect(void){return ESP_OK;}
esp_err_t mqtt_connect_api(const char *host,uint32_t port,const char *user,const char *pass,bool tls,bool provided){(void)host;(void)port;(void)user;(void)pass;(void)tls;(void)provided;return ESP_OK;}
esp_err_t mqtt_configure_api(const char *host,uint32_t port,const char *user,const char *pass,bool tls,bool provided,bool enabled){(void)enabled;return mqtt_connect_api(host,port,user,pass,tls,provided);}

static unsigned pair_requests,remove_requests;
static esp_err_t remove_result=ESP_OK;
esp_err_t touch_manager_remove(const char *address,uint32_t generation){assert(!strcmp(address,"AA:BB:CC:DD:EE:FF")&&generation==7);++remove_requests;return remove_result;}
esp_err_t touch_manager_scan(void){return ESP_OK;}
esp_err_t touch_manager_login(const char *email,const char *password){assert(!strcmp(email,"fixture@example.invalid")&&!strcmp(password,"public-fixture"));return ESP_OK;}
esp_err_t touch_manager_logout(void){return ESP_OK;}
esp_err_t touch_manager_pair(const char *address){assert(!strcmp(address,"AA:BB:CC:DD:EE:FF"));++pair_requests;return ESP_OK;}
cJSON *touch_manager_export(void){return cJSON_CreateObject();}
cJSON *touch_manager_export_progress(void)
{
    cJSON *root=cJSON_CreateObject();
    cJSON_AddBoolToObject(root,"progress_only",true);
    return root;
}
static char last_warning[128];
void skac_test_log_warning(const char *tag,const char *format,...)
{
    assert(!strcmp(tag,"web"));
    va_list args;
    va_start(args,format);
    vsnprintf(last_warning,sizeof(last_warning),format,args);
    va_end(args);
}
size_t heap_caps_get_free_size(unsigned caps){assert(caps==MALLOC_CAP_8BIT);return 1234;}
size_t heap_caps_get_largest_free_block(unsigned caps){assert(caps==MALLOC_CAP_8BIT);return 456;}
static void *fail_print_buffer(size_t size){return size==256?NULL:malloc(size);}
static bool fresh=true,ap=true;static unsigned saves,station,ap_saves,scan_calls;
static esp_err_t scan_result=ESP_OK;
static wifi_scan_done_fn scan_done;
static void *scan_context;
static httpd_req_t completed_scan;
static bool async_oom, client_gone;
static unsigned async_opened, async_closed;
esp_err_t httpd_req_async_handler_begin(httpd_req_t *req,httpd_req_t **out)
{
    if(async_oom)return ESP_ERR_NO_MEM;
    *out=malloc(sizeof(**out));
    assert(*out);
    **out=*req;
    ++async_opened;
    return ESP_OK;
}
esp_err_t httpd_req_async_handler_complete(httpd_req_t *req)
{
    completed_scan=*req;
    free(req);
    ++async_closed;
    return ESP_OK;
}
static char saved_tz_name[48];
esp_err_t wifi_timezone_save(const char *timezone,const char *name)
{
    if(strcmp(timezone,"CET-1CEST,M3.5.0,M10.5.0/3"))return ESP_ERR_INVALID_ARG;
    snprintf(saved_tz_name,sizeof(saved_tz_name),"%s",name);
    return ESP_OK;
}
int32_t wifi_ntp_synced_ago_s(void){return -1;}
bool wifi_timezone_valid(const char *timezone){return !strcmp(timezone,"CET-1CEST,M3.5.0,M10.5.0/3");}
static bool tz_applied=true;
bool access_manager_set_timezone(const char *timezone){(void)timezone;return tz_applied;}
bool access_manager_timezone_applied(void){return tz_applied;}
static unsigned ntp_saves;
esp_err_t wifi_ntp_save(const char *server)
{
    if(strcmp(server,"192.168.1.5"))return ESP_ERR_INVALID_ARG;
    ++ntp_saves;
    return ESP_OK;
}

esp_err_t httpd_start(httpd_handle_t *h,const httpd_config_t *c){assert(c->max_open_sockets==4&&c->lru_purge_enable);*h=routes;return ESP_OK;}
esp_err_t httpd_stop(httpd_handle_t h){(void)h;return ESP_OK;}
esp_err_t httpd_register_uri_handler(httpd_handle_t h,const httpd_uri_t *r){(void)h;assert(count<44);routes[count++]=*r;return ESP_OK;}
static const char *header(httpd_req_t *r,const char *name){if(!strcmp(name,"Authorization"))return r->authorization;if(!strcmp(name,"Origin"))return r->origin;if(!strcmp(name,"Host"))return r->host;if(!strcmp(name,"Content-Type"))return r->type;if(!strcmp(name,"X-SKAC-HTTP-Action"))return r->http_action_marker;return NULL;}
size_t httpd_req_get_hdr_value_len(httpd_req_t *r,const char *n){const char *v=header(r,n);return v?strlen(v):0;}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r,const char *n,char *out,size_t cap){const char *v=header(r,n);if(!v||strlen(v)>=cap)return ESP_FAIL;memcpy(out,v,strlen(v)+1);return ESP_OK;}
int httpd_req_recv(httpd_req_t *r,char *out,size_t n){size_t left=r->content_len-r->read;if(n>left)n=left;memcpy(out,r->body+r->read,n);r->read+=n;return (int)n;}
esp_err_t httpd_resp_set_status(httpd_req_t *r,const char *s){r->status=atoi(s);return ESP_OK;}
esp_err_t httpd_resp_set_type(httpd_req_t *r,const char *s){(void)r;(void)s;return ESP_OK;}
static unsigned frame_denials;
esp_err_t httpd_resp_set_hdr(httpd_req_t *r,const char *n,const char *v){(void)r;if(!strcmp(n,"X-Frame-Options")){assert(!strcmp(v,"DENY"));++frame_denials;}return ESP_OK;}
esp_err_t httpd_resp_sendstr(httpd_req_t *r,const char *s){if(client_gone)return ESP_FAIL;snprintf(r->response,sizeof(r->response),"%s",s);return ESP_OK;}
esp_err_t httpd_resp_send(httpd_req_t *r,const char *s,ssize_t n){(void)r;(void)s;(void)n;return ESP_OK;}
int mbedtls_base64_decode(unsigned char *out,size_t cap,size_t *n,const unsigned char *s,size_t len){const char *fixture="dXNlcjpwYXNzd29yZA==";if(len!=strlen(fixture)||memcmp(s,fixture,len)||cap<13)return -1;memcpy(out,"user:password",13);*n=13;return 0;}
esp_err_t auth_manager_status(void){return ESP_OK;}
bool auth_manager_setup_allowed(void){return fresh;}
bool auth_manager_is_enabled(void){return !fresh;}
cJSON *auth_manager_config_export(void){cJSON *o=cJSON_CreateObject();cJSON_AddBoolToObject(o,"enabled",!fresh);cJSON_AddBoolToObject(o,"password_set",!fresh);return o;}
bool auth_manager_verify_credentials(const char *u,const char *p){return !strcmp(u,"user")&&!strcmp(p,"password");}
esp_err_t auth_manager_config_update_from_json(const cJSON *o,const char **err){(void)err;fresh=!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o,"enabled"));return ESP_OK;}
bool wifi_ap_is_active(void){return ap;}
void wifi_allow_station(void){++station;}
const char *wifi_status_str(wifi_status_t s){(void)s;return "not config";}
wifi_status_t wifi_get_status(void){return WIFI_STATUS_NOT_CONFIG;}
bool wifi_get_sta_ip(char *out,size_t n){if(n)out[0]=0;return false;}
bool wifi_arm_ap_handoff(void){return true;}
void wifi_complete_ap_handoff(void){}
esp_err_t wifi_connect_api(const char *s,const char *p,bool provided){assert(!strcmp(s,"lab")&&!strcmp(p,"fixture")&&provided);++saves;return ESP_OK;}
static esp_err_t ap_start_result;
esp_err_t wifi_start_ap(void){ap=ap_start_result==ESP_OK;return ap_start_result;}
void wifi_stop_ap(void){ap=false;}
esp_err_t wifi_clean_credentials(void){return ESP_OK;}
void wifi_ap_load_config(wifi_ap_settings_t *settings){memset(settings,0,sizeof(*settings));snprintf(settings->ssid,sizeof(settings->ssid),"SKAC-test");snprintf(settings->password,sizeof(settings->password),"public-test");}
esp_err_t wifi_ap_save_config(const wifi_ap_settings_t *settings){assert(settings->ssid[0]);++ap_saves;return ESP_OK;}
cJSON *wifi_ap_config_export(void){cJSON *o=cJSON_CreateObject();cJSON_AddStringToObject(o,"ssid","SKAC-test");cJSON_AddBoolToObject(o,"password_set",true);return o;}
bool wifi_scan_pending(void){return scan_done!=NULL;}
esp_err_t wifi_scan_request(wifi_scan_done_fn done,void *context)
{
    ++scan_calls;
    if(scan_result!=ESP_OK)return scan_result;
    assert(!scan_done);
    scan_done=done;
    scan_context=context;
    return ESP_OK;
}
static void finish_scan(esp_err_t err,const char *json)
{
    assert(scan_done);
    scan_done(scan_context,err,json?cJSON_Parse(json):NULL);
    scan_done=NULL;
    scan_context=NULL;
    assert(async_closed==async_opened);
}
cJSON *wifi_config_export(wifi_export_view_t v){(void)v;return cJSON_CreateObject();}
static char web_host[WIFI_WEB_HOST_SIZE];static unsigned web_host_saves;
const char *wifi_web_host(void){return web_host;}
const char *wifi_device_hostname(void){return "skac-d4794c";}
esp_err_t wifi_web_host_save(const char *name){if(strchr(name,' '))return ESP_ERR_INVALID_ARG;snprintf(web_host,sizeof(web_host),"%s",name);++web_host_saves;return ESP_OK;}
static const char *request_host="192.168.4.1";
static httpd_req_t request_marked(const char *uri,httpd_method_t method,const char *body,bool auth,const char *origin,const char *type,const char *marker){httpd_req_t r={.uri=uri,.method=method,.body=body,.content_len=body?strlen(body):0,.status=200,.authorization=auth?"Basic dXNlcjpwYXNzd29yZA==":NULL,.origin=origin,.host=request_host,.type=type,.http_action_marker=marker};for(size_t i=0;i<count;++i)if(!strcmp(routes[i].uri,uri)&&routes[i].method==method){assert(routes[i].handler(&r)==ESP_OK);return r;}assert(false);return r;}
static httpd_req_t request(const char *uri,httpd_method_t method,const char *body,bool auth,const char *origin,const char *type){return request_marked(uri,method,body,auth,origin,type,NULL);}
int main(void)
{
    assert(web_manager_start()==ESP_OK&&count==41);
    assert(ACCESS_HTTP_JSON_MAX==8u*1024u);
    httpd_req_t portal={.uri="/generate_204",.method=HTTP_GET};assert(not_found(&portal,HTTPD_404_NOT_FOUND)==ESP_OK&&portal.status==302);
    portal.uri="/api/missing";assert(not_found(&portal,HTTPD_404_NOT_FOUND)==ESP_OK&&portal.status==404);
    httpd_req_t r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200);
    // No other site may show the UI in a frame.
    frame_denials=0;r=request("/",HTTP_GET,NULL,false,NULL,NULL);assert(frame_denials==1);
    r=request("/api/keypad/progress",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200&&!strcmp(r.response,"{\"progress_only\":true}"));
    cJSON_Hooks hooks={fail_print_buffer,free};
    cJSON_InitHooks(&hooks);
    r=request("/api/keypad/progress",HTTP_GET,NULL,false,NULL,NULL);
    cJSON_InitHooks(NULL);
    assert(r.status==500&&strstr(r.response,"json error"));
    assert(!strcmp(last_warning,"JSON response failed route=/api/keypad/progress free=1234 largest=456"));
    r=request("/api/wifi/config",HTTP_POST,"{\"ntp_server\":\"192.168.1.5\"}",false,NULL,"application/json");
    assert(r.status==200 && ntp_saves==1);
    r=request("/api/wifi/config",HTTP_POST,"{\"ntp_server\":42}",false,NULL,"application/json");
    assert(r.status==400 && ntp_saves==1);
    r=request("/api/wifi/config",HTTP_POST,"{\"ntp_server\":\"192.168.1.5\",\"timezone\":\"CET-1CEST,M3.5.0,M10.5.0/3\",\"timezone_name\":\"Europe/Rome\"}",false,NULL,"application/json");
    assert(r.status==200 && !strcmp(saved_tz_name,"Europe/Rome"));
    r=request("/api/wifi/config",HTTP_POST,"{\"ntp_server\":\"192.168.1.5\",\"timezone\":\"CET-1CEST,M3.5.0,M10.5.0/3\",\"timezone_name\":7}",false,NULL,"application/json");
    assert(r.status==400 && strstr(r.response,"Choose a time zone"));
    // An invalid rule is refused before anything is saved, the NTP server included.
    const unsigned ntp_before=ntp_saves;
    r=request("/api/wifi/config",HTTP_POST,"{\"ntp_server\":\"192.168.1.5\",\"timezone\":\"CET\"}",false,NULL,"application/json");
    assert(r.status==400 && strstr(r.response,"Choose a time zone") && ntp_saves==ntp_before);
    // A rule that cannot be applied is reported, and local time is not shown.
    tz_applied=false;
    r=request("/api/wifi/config",HTTP_POST,"{\"ntp_server\":\"192.168.1.5\",\"timezone\":\"CET-1CEST,M3.5.0,M10.5.0/3\"}",false,NULL,"application/json");
    assert(r.status==400 && strstr(r.response,"not applied"));
    r=request("/api/wifi/config",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200 && strstr(r.response,"\"local_time\":\"\""));
    tz_applied=true;
    r=request("/api/wifi/config",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200 && strstr(r.response,"\"local_time\":\"20") && strstr(r.response,"\"synced_ago_s\":-1"));
    // ADR-044: the API answers only requests addressed to the controller.
    request_host="gate.example";
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==403&&strstr(r.response,"Unknown host name"));
    r=request("/",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200);
    request_host="SKAC-D4794C:80";
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200);
    r=request("/api/wifi/config",HTTP_POST,"{\"web_host\":\"Gate.Example\"}",false,"http://SKAC-D4794C:80","application/json");
    assert(r.status==200&&web_host_saves==1);
    request_host="gate.example";
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200);
    r=request("/api/wifi/config",HTTP_POST,"{\"web_host\":\"bad name\"}",false,NULL,"application/json");
    assert(r.status==400&&web_host_saves==1&&!strcmp(web_host,"Gate.Example"));
    r=request("/api/wifi/config",HTTP_POST,"{\"web_host\":\"x\",\"ntp_server\":\"192.168.1.5\"}",false,NULL,"application/json");
    assert(r.status==400&&web_host_saves==1);
    r=request("/api/wifi/config",HTTP_POST,"{\"web_host\":\"\"}",false,NULL,"application/json");
    assert(r.status==200&&web_host_saves==2&&!web_host[0]);
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==403);
    request_host=NULL;
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==403);
    request_host="192.168.4.1";
    r=request("/api/actions/details",HTTP_POST,"{\"id\":7,\"revision\":3}",false,"http://192.168.4.1","application/json");
    assert(r.status==200&&details_reads==1&&details_id==7&&details_revision==3&&strstr(r.response,"token_configured"));
    r=request("/api/actions/details",HTTP_POST,"{\"id\":7,\"revision\":3}",false,"http://attacker","application/json");
    assert(r.status==400&&details_reads==1);
    r=request("/api/actions/details",HTTP_POST,"{\"id\":7,\"revision\":3}",false,NULL,"text/plain");
    assert(r.status==400&&details_reads==1);
    details_ok=false;r=request("/api/actions/details",HTTP_POST,"{\"id\":7,\"revision\":3}",false,NULL,"application/json");
    assert(r.status==409&&details_reads==2&&strstr(r.response,"revision"));details_ok=true;
    r=request("/api/actions/details",HTTP_POST,"{\"id\":7.5,\"revision\":3}",false,NULL,"application/json");
    assert(r.status==400&&details_reads==2);
    r=request("/api/actions/details",HTTP_POST,"{\"id\":7,\"revision\":3} trailing",false,NULL,"application/json");
    assert(r.status==400&&details_reads==2);
    static const char prefix[] =
        "{\"op\":\"action\",\"kind\":\"http\",\"name\":\"Webhook\",\"method\":\"POST\","
        "\"url\":\"https://example.invalid/path\",\"headers\":\"X-Label: \\\"café\\\"\\t\",\"body\":\"";
    char large_http_json[sizeof(prefix) + 6u * ACCESS_HTTP_BODY_MAX + 2u];
    memcpy(large_http_json, prefix, sizeof(prefix) - 1u);
    char *tail = large_http_json + sizeof(prefix) - 1u;
    for (size_t i = 0; i < ACCESS_HTTP_BODY_MAX; i++, tail += 6)
        memcpy(tail, "\\u0009", 6);
    memcpy(tail, "\"}", 3);
    assert(strlen(large_http_json) > ACCESS_HTTP_JSON_MAX);
    const unsigned edits_before_http = access_edits;
    r=request_marked("/api/access",HTTP_POST,large_http_json,false,NULL,"application/json","1");
    assert(r.status==200&&access_edits==edits_before_http+1);
    assert(edited_http_body_length==ACCESS_HTTP_BODY_MAX);
    assert(strspn(edited_http_body,"\t")==ACCESS_HTTP_BODY_MAX);
    assert(!strcmp(edited_http_url,"https://example.invalid/path"));
    assert(!strcmp(edited_http_headers,"X-Label: \"café\"\t"));
    r=request("/api/access",HTTP_POST,large_http_json,false,NULL,"application/json");
    assert(r.status==400&&!r.read&&access_edits==edits_before_http+1);
    char *kind = strstr(large_http_json, "\"http\"");
    assert(kind);
    memcpy(kind + 1, "mqtt", 4);
    r=request_marked("/api/access",HTTP_POST,large_http_json,false,NULL,"application/json","1");
    assert(r.status==400&&access_edits==edits_before_http+1);
    r=request_marked("/api/access",HTTP_POST,"{\"op\":\"action\",\"kind\":\"http\",\"body\":\"bad\\u0000tail\"}",false,NULL,"application/json","1");
    assert(r.status==400&&access_edits==edits_before_http+1);
    // S1b: configuration writes are refused, retryably, while TLS holds the gate.
    tls_busy=true;
    r=request("/api/access",HTTP_POST,"{\"op\":\"output\"}",false,NULL,"application/json");
    assert(r.status==503&&!r.read&&access_edits==edits_before_http+1);
    r=request("/api/keypad",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==503);
    // Backup restore routes are device-only (SKAC_HTTP_HOST_TEST); checked on the bench.
    tls_busy=false;
    r=request("/api/wifi/connect",HTTP_POST,"{\"ssid\":\"lab\",\"password\":\"fixture\"}",false,NULL,"application/json");
    assert(r.status==200&&saves==1); // no forced administrator setup
    const char *manual="{\"id\":1,\"revision\":1,\"confirm\":true}";
    r=request("/api/actions/test",HTTP_POST,manual,false,"http://attacker","application/json");assert(r.status==400&&!manual_tests);
    r=request("/api/actions/test",HTTP_POST,manual,false,NULL,"text/plain");assert(r.status==400&&!manual_tests);
    r=request("/api/actions/test",HTTP_POST,manual,false,"http://192.168.4.1","application/json");assert(r.status==200&&manual_tests==1);
    const char *pair="{\"device_id\":\"AA:BB:CC:DD:EE:FF\"}";
    r=request("/api/keypad/pair",HTTP_POST,"{}",false,NULL,"application/json"); assert(r.status==400&&!pair_requests);
    r=request("/api/keypad/pair",HTTP_POST,pair,false,"http://attacker","application/json"); assert(r.status==400&&!pair_requests);
    r=request("/api/keypad/pair",HTTP_POST,pair,false,"http://192.168.4.1","application/json");
    assert(r.status==200&&pair_requests==1&&!strstr(r.response,"public-fixture"));
    const char *remove="{\"device_id\":\"AA:BB:CC:DD:EE:FF\",\"generation\":7}";
    r=request("/api/keypad/remove",HTTP_POST,"{}",false,NULL,"application/json");assert(r.status==400&&!remove_requests);
    r=request("/api/keypad/remove",HTTP_POST,"{\"device_id\":\"AA:BB:CC:DD:EE:FF\",\"generation\":1.5}",false,NULL,"application/json");assert(r.status==400&&!remove_requests);
    r=request("/api/keypad/remove",HTTP_POST,remove,false,"http://attacker","application/json");assert(r.status==400&&!remove_requests);
    r=request("/api/keypad/remove",HTTP_POST,remove,false,"http://192.168.4.1","application/json");assert(r.status==200&&remove_requests==1);
    remove_result=ESP_FAIL;r=request("/api/keypad/remove",HTTP_POST,remove,false,NULL,"application/json");assert(r.status==400&&remove_requests==2);remove_result=ESP_OK;
    r=request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    assert(!r.response[0] && scan_calls==1 && async_opened==1 && async_closed==0);
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);assert(r.status==200 && r.response[0]);
    r=request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==409 && strstr(r.response,"already running") && scan_calls==1 && async_opened==1);
    finish_scan(ESP_OK,"[{\"ssid\":\"public-fixture\",\"rssi\":-40}]");
    assert(completed_scan.status==200 && strstr(completed_scan.response,"public-fixture"));
    request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    finish_scan(ESP_OK,"[]");assert(!strcmp(completed_scan.response,"[]"));
    request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    finish_scan(ESP_ERR_INVALID_STATE,NULL);assert(completed_scan.status==409);
    request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    finish_scan(ESP_FAIL,NULL);assert(completed_scan.status==400);
    async_oom=true;r=request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);async_oom=false;
    assert(r.status==503 && !scan_done && async_opened==async_closed);
    scan_result=ESP_FAIL;r=request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);scan_result=ESP_OK;
    assert(r.status==503 && !scan_done && async_opened==async_closed);
    request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    client_gone=true;finish_scan(ESP_OK,"[]");client_gone=false;
    request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);
    finish_scan(ESP_OK,"[]");assert(completed_scan.status==200);
    r=request("/api/ap/config",HTTP_GET,NULL,false,NULL,NULL);assert(r.status==200&&!strstr(r.response,"public-test"));
    r=request("/api/ap/config",HTTP_POST,"{\"enabled\":false,\"ssid\":\"SKAC-test\",\"password\":\"public-test\",\"password_confirmation\":\"wrong\"}",false,NULL,"application/json");assert(r.status==400&&!ap_saves);
    r=request("/api/ap/config",HTTP_POST,"{\"enabled\":true,\"ssid\":\"SKAC-test\"}",false,NULL,"application/json");assert(r.status==200&&ap_saves==1);
    r=request("/api/ap/stop",HTTP_POST,"{}",false,NULL,"application/json");assert(r.status==400&&ap);
    ap=false;ap_start_result=ESP_FAIL;
    r=request("/api/ap/start",HTTP_POST,"{}",false,NULL,"application/json");
    assert(r.status==400&&!ap&&strstr(r.response,"Could not start the setup AP"));
    r=request("/api/ap/config",HTTP_POST,"{\"enabled\":true,\"ssid\":\"SKAC-test\"}",false,NULL,"application/json");
    assert(r.status==400&&ap_saves==2&&!ap&&strstr(r.response,"AP settings saved"));
    ap_start_result=ESP_OK;
    r=request("/api/ap/start",HTTP_POST,"{}",false,NULL,"application/json");assert(r.status==200&&ap);
    r=request("/api/keypad/account",HTTP_POST,"{\"email\":\"fixture@example.invalid\",\"password\":\"public-fixture\"}",false,NULL,"application/json");assert(r.status==200&&!strstr(r.response,"public-fixture"));
    const char *mismatch="{\"enabled\":true,\"username\":\"user\",\"password\":\"password\",\"password_confirmation\":\"different\"}";
    r=request("/api/auth/config",HTTP_POST,mismatch,false,NULL,"application/json");
    assert(r.status==400&&fresh); // mismatch is rejected before persistence
    const char *missing="{\"enabled\":true,\"username\":\"user\",\"password\":\"password\"}";
    r=request("/api/auth/config",HTTP_POST,missing,false,NULL,"application/json");
    assert(r.status==400&&fresh);
    const char *matching="{\"enabled\":true,\"username\":\"user\",\"password\":\"password\",\"password_confirmation\":\"password\"}";
    r=request("/api/auth/config",HTTP_POST,matching,false,"http://attacker","application/json");
    assert(r.status==400&&fresh);
    r=request("/api/auth/config",HTTP_POST,matching,false,"http://192.168.4.1","application/json");
    assert(r.status==200&&!fresh);
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);assert(r.status==401);
    r=request("/api/actions/test",HTTP_POST,manual,false,NULL,"application/json");assert(r.status==401&&manual_tests==1);
    r=request("/api/actions/test",HTTP_POST,manual,true,"http://192.168.4.1","application/json");assert(r.status==200&&manual_tests==2);
    const unsigned scans_before=scan_calls;r=request("/api/wifi/scan",HTTP_GET,NULL,false,NULL,NULL);assert(r.status==401&&scan_calls==scans_before);
    r=request("/api/keypad/pair",HTTP_POST,pair,false,NULL,"application/json");assert(r.status==401&&pair_requests==1);
    r=request("/api/status",HTTP_GET,NULL,true,NULL,NULL);assert(r.status==200);
    r=request("/api/wifi/connect",HTTP_POST,"{}",true,NULL,"text/plain");assert(r.status==400&&saves==1);
    r=request("/api/auth/config",HTTP_POST,"{\"enabled\":false}",false,NULL,"application/json");assert(r.status==401&&!fresh);
    r=request("/api/auth/config",HTTP_POST,"{\"enabled\":false}",true,NULL,"application/json");assert(r.status==200&&fresh);
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);assert(r.status==200);
    char large[600];memset(large,'x',sizeof(large)-1);large[599]=0;
    r=request("/api/wifi/connect",HTTP_POST,large,false,NULL,"application/json");assert(r.status==400&&saves==1);
    fresh=false;r=request("/api/keypad/remove",HTTP_POST,remove,false,NULL,"application/json");assert(r.status==401&&remove_requests==2);
    puts("optional auth/confirmation/disable/HTTP policy passed (SDK mocks)");
}
