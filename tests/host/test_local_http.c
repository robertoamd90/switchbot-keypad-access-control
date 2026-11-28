// SPDX-License-Identifier: GPL-3.0-only
#include "esp_http_server.h"
#include "auth_manager.h"
#include "wifi_manager.h"
#include "web_manager.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// Real handler/cJSON, mocked SDK/network/auth state. Not HTTP wire/Basic crypto,
// Wi-Fi, NVS or hardware proof. Actual base64/native APIs are compile-checked.
const uint8_t fake_html_start[] asm("_binary_index_html_start")="html";
const uint8_t fake_html_end[] asm("_binary_index_html_end")="";
const uint8_t handoff_start[] asm("_binary_wifi_handoff_html_start")="html";
const uint8_t handoff_end[] asm("_binary_wifi_handoff_html_end")="";
static httpd_uri_t routes[12];static size_t count;
static unsigned pair_requests;
esp_err_t touch_manager_scan(void){return ESP_OK;}
esp_err_t touch_manager_pair(const char *address,const char *email,const char *password){assert(!strcmp(address,"AA:BB:CC:DD:EE:FF")&&!strcmp(email,"fixture@example.invalid")&&!strcmp(password,"public-fixture"));++pair_requests;return ESP_OK;}
cJSON *touch_manager_export(void){return cJSON_CreateObject();}
static bool fresh=true,ap=true;static unsigned saves,station;
esp_err_t httpd_start(httpd_handle_t *h,const httpd_config_t *c){assert(c->max_open_sockets==4);*h=routes;return ESP_OK;}
esp_err_t httpd_stop(httpd_handle_t h){(void)h;return ESP_OK;}
esp_err_t httpd_register_uri_handler(httpd_handle_t h,const httpd_uri_t *r){(void)h;assert(count<12);routes[count++]=*r;return ESP_OK;}
static const char *header(httpd_req_t *r,const char *name){if(!strcmp(name,"Authorization"))return r->authorization;if(!strcmp(name,"Origin"))return r->origin;if(!strcmp(name,"Host"))return r->host;if(!strcmp(name,"Content-Type"))return r->type;return NULL;}
size_t httpd_req_get_hdr_value_len(httpd_req_t *r,const char *n){const char *v=header(r,n);return v?strlen(v):0;}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r,const char *n,char *out,size_t cap){const char *v=header(r,n);if(!v||strlen(v)>=cap)return ESP_FAIL;memcpy(out,v,strlen(v)+1);return ESP_OK;}
int httpd_req_recv(httpd_req_t *r,char *out,size_t n){size_t left=r->content_len-r->read;if(n>left)n=left;memcpy(out,r->body+r->read,n);r->read+=n;return (int)n;}
esp_err_t httpd_resp_set_status(httpd_req_t *r,const char *s){r->status=atoi(s);return ESP_OK;}
esp_err_t httpd_resp_set_type(httpd_req_t *r,const char *s){(void)r;(void)s;return ESP_OK;}
esp_err_t httpd_resp_set_hdr(httpd_req_t *r,const char *n,const char *v){(void)r;(void)n;(void)v;return ESP_OK;}
esp_err_t httpd_resp_sendstr(httpd_req_t *r,const char *s){snprintf(r->response,sizeof(r->response),"%s",s);return ESP_OK;}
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
cJSON *wifi_config_export(wifi_export_view_t v){(void)v;return cJSON_CreateObject();}
static httpd_req_t request(const char *uri,httpd_method_t method,const char *body,bool auth,const char *origin,const char *type){httpd_req_t r={.uri=uri,.method=method,.body=body,.content_len=body?strlen(body):0,.status=200,.authorization=auth?"Basic dXNlcjpwYXNzd29yZA==":NULL,.origin=origin,.host="192.168.4.1",.type=type};for(size_t i=0;i<count;++i)if(!strcmp(routes[i].uri,uri)&&routes[i].method==method){assert(routes[i].handler(&r)==ESP_OK);return r;}assert(false);return r;}
int main(void)
{
    assert(web_manager_start()==ESP_OK&&count==11);
    httpd_req_t r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);
    assert(r.status==200);
    r=request("/api/wifi/connect",HTTP_POST,"{\"ssid\":\"lab\",\"password\":\"fixture\"}",false,NULL,"application/json");
    assert(r.status==200&&saves==1); // no forced administrator setup
    const char *pair="{\"address\":\"AA:BB:CC:DD:EE:FF\",\"email\":\"fixture@example.invalid\",\"password\":\"public-fixture\",\"confirmed_touch\":true}";
    r=request("/api/keypad/pair",HTTP_POST,"{}",false,NULL,"application/json"); assert(r.status==400&&!pair_requests);
    r=request("/api/keypad/pair",HTTP_POST,pair,false,"http://attacker","application/json"); assert(r.status==400&&!pair_requests);
    r=request("/api/keypad/pair",HTTP_POST,pair,false,"http://192.168.4.1","application/json");
    assert(r.status==200&&pair_requests==1&&!strstr(r.response,"public-fixture"));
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
    r=request("/api/keypad/pair",HTTP_POST,pair,false,NULL,"application/json");assert(r.status==401&&pair_requests==1);
    r=request("/api/status",HTTP_GET,NULL,true,NULL,NULL);assert(r.status==200);
    r=request("/api/wifi/connect",HTTP_POST,"{}",true,NULL,"text/plain");assert(r.status==400&&saves==1);
    r=request("/api/auth/config",HTTP_POST,"{\"enabled\":false}",false,NULL,"application/json");assert(r.status==401&&!fresh);
    r=request("/api/auth/config",HTTP_POST,"{\"enabled\":false}",true,NULL,"application/json");assert(r.status==200&&fresh);
    r=request("/api/status",HTTP_GET,NULL,false,NULL,NULL);assert(r.status==200);
    char large[600];memset(large,'x',sizeof(large)-1);large[599]=0;
    r=request("/api/wifi/connect",HTTP_POST,large,false,NULL,"application/json");assert(r.status==400&&saves==1);
    puts("optional auth/confirmation/disable/HTTP policy passed (SDK mocks)");
}
