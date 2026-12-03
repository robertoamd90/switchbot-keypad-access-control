// SPDX-License-Identifier: GPL-3.0-only
// Loopback-only TCP adapter for the ESP HTTP client calls made by SKAC.
#include "access_http_send.h"
#include "access_settings.h"
#include "esp_http_client.h"
#include <arpa/inet.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

static struct mock_client {
    int fd, port, status;
    const char *path, *verb;
    char headers[256];
    unsigned timeout;
    int buffer_size_tx;
} client;

static int send_saved_bearer(const char *url, const char *method, int expected,
                            const char *token)
{
    access_settings_t settings;
    access_settings_init(&settings, SKAC_TARGET_ESP32);
    cJSON *edit = cJSON_CreateObject();
    assert(edit && cJSON_AddStringToObject(edit, "op", "action") &&
           cJSON_AddNumberToObject(edit, "id", 0) &&
           cJSON_AddStringToObject(edit, "name", "loopback bearer") &&
           cJSON_AddStringToObject(edit, "kind", "http") &&
           cJSON_AddStringToObject(edit, "method", method) &&
           cJSON_AddStringToObject(edit, "url", url) &&
           cJSON_AddStringToObject(edit, "headers", "Content-Type: application/json") &&
           cJSON_AddStringToObject(edit, "body", "{\"event\":42}") &&
           cJSON_AddStringToObject(edit, "auth_mode", "bearer") &&
           cJSON_AddStringToObject(edit, "bearer_token", token));
    const char *error = NULL;
    assert(access_settings_edit(&settings, edit, &error) == SKAC_OK);
    cJSON_Delete(edit);
    const char *saved_url, *saved_headers, *saved_body;
    access_http_unpack(&settings.actions[0], &saved_url, &saved_headers, &saved_body);
    const char *saved_method = access_http_method(&settings.actions[0]);
    assert(saved_method && !strcmp(saved_method, method));
    /* access_http_send parses header lines in place, as the worker does with
       its private request copy. Preserve the committed packed settings here. */
    char *transport_headers = malloc(strlen(saved_headers) + 1u);
    assert(transport_headers);
    strcpy(transport_headers, saved_headers);
    const int status = access_http_send(saved_url, saved_method, transport_headers,
                                        saved_body, 200);
    free(transport_headers);
    access_settings_release(&settings);
    assert(status == expected);
    return status;
}
int esp_crt_bundle_attach(void *p){(void)p;return ESP_OK;}
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c)
{
    assert(c->disable_auto_redirect && c->max_authorization_retries==-1);
    assert(c->buffer_size==512 && c->buffer_size_tx>=512);
    if(!strncmp(c->url,"https://",8)){
        assert(c->crt_bundle_attach==esp_crt_bundle_attach);
        return NULL; // simulate TLS verifier failure
    }
    const char *prefix="http://127.0.0.1:";
    assert(!strncmp(c->url,prefix,strlen(prefix)) && !c->crt_bundle_attach);
    char *end;
    client.port=(int)strtol(c->url+strlen(prefix),&end,10);
    assert(*end=='/');
    client.path=end;
    client.fd=-1;
    client.headers[0]=0;
    client.timeout=(unsigned)c->timeout_ms;
    client.buffer_size_tx=c->buffer_size_tx;
    static const char *verbs[]={"GET","POST","PUT","PATCH","DELETE"};
    client.verb=verbs[c->method];
    return &client;
}
esp_err_t esp_http_client_set_header(esp_http_client_handle_t c,const char *name,const char *value)
{
    assert(c->buffer_size_tx >= (int)(strlen(name)+strlen(value)+5u));
    size_t used=strlen(c->headers);
    int n=snprintf(c->headers+used,sizeof(c->headers)-used,"%s: %s\r\n",name,value);
    return n>=0 && (size_t)n<sizeof(c->headers)-used?ESP_OK:ESP_FAIL;
}
esp_err_t esp_http_client_open(esp_http_client_handle_t c,int size)
{
    c->fd=socket(AF_INET,SOCK_STREAM,0);
    assert(c->fd>=0);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(c->port),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    if(connect(c->fd,(void *)&addr,sizeof(addr))<0)return ESP_FAIL;
    struct timeval limit={.tv_sec=c->timeout/1000,.tv_usec=(c->timeout%1000)*1000};
    assert(setsockopt(c->fd,SOL_SOCKET,SO_RCVTIMEO,&limit,sizeof(limit))==0);
    // The pinned SDK needs its request line and default User-Agent on
    // the first TX page even when the caller provides no custom headers.
    assert((size_t)c->buffer_size_tx >= strlen(c->verb) + strlen(c->path) + 12u + 38u);
    char request[2048];
    int n=snprintf(request,sizeof(request),"%s %s HTTP/1.0\r\n%sContent-Length: %d\r\n\r\n",c->verb,c->path,c->headers,size);
    assert(n>0 && n<(int)sizeof(request));
    return write(c->fd,request,(size_t)n)==n?ESP_OK:ESP_FAIL;
}
int esp_http_client_write(esp_http_client_handle_t c,const char *body,int n)
{ return (int)write(c->fd,body,n>3?3:(size_t)n); }
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c)
{
    char line[64]={0};
    for(size_t i=0;i<sizeof(line)-1;i++){
        if(read(c->fd,line+i,1)!=1)return -1;
        if(line[i]=='\n')return sscanf(line,"HTTP/%*s %d",&c->status)==1?0:-1;
    }
    return -1;
}
int esp_http_client_get_status_code(esp_http_client_handle_t c){return c->status;}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t c){if(c->fd>=0)close(c->fd);return ESP_OK;}
int main(int argc,char **argv)
{
    if (argc == 6 && !strcmp(argv[1], "--saved-bearer")) {
        (void)send_saved_bearer(argv[2], argv[3], atoi(argv[4]), argv[5]);
        return 0;
    }
    assert(argc==4 || argc==5);
    char headers[]="Authorization: Bearer synthetic\nContent-Type: application/json";
    if (argc==5) {
        assert(!strcmp(argv[4],"no-headers"));
        headers[0]=0;
    }
    int status=access_http_send(argv[1],argv[2],headers,"{\"event\":42}",200);
    assert(status==atoi(argv[3]));
}
