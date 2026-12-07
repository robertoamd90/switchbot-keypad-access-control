// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
typedef enum { HTTP_GET, HTTP_POST } httpd_method_t;
typedef struct {const char *uri;httpd_method_t method;size_t content_len;const char *body,*authorization,*origin,*host,*type,*http_action_marker;size_t read;int status;char response[2048];} httpd_req_t;
typedef void *httpd_handle_t;
typedef int httpd_err_code_t;
#define HTTPD_404_NOT_FOUND 4
esp_err_t httpd_register_err_handler(httpd_handle_t,httpd_err_code_t,esp_err_t (*)(httpd_req_t *,httpd_err_code_t));
typedef struct {int stack_size,max_open_sockets,recv_wait_timeout,send_wait_timeout,max_uri_handlers;bool lru_purge_enable;} httpd_config_t;
#define HTTPD_DEFAULT_CONFIG() ((httpd_config_t){0})
typedef struct {const char *uri;httpd_method_t method;esp_err_t (*handler)(httpd_req_t *);} httpd_uri_t;
esp_err_t httpd_start(httpd_handle_t *,const httpd_config_t *);
esp_err_t httpd_stop(httpd_handle_t);
esp_err_t httpd_register_uri_handler(httpd_handle_t,const httpd_uri_t *);
size_t httpd_req_get_hdr_value_len(httpd_req_t *,const char *);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *,const char *,char *,size_t);
int httpd_req_recv(httpd_req_t *,char *,size_t);
esp_err_t httpd_resp_set_status(httpd_req_t *,const char *);
esp_err_t httpd_resp_set_type(httpd_req_t *,const char *);
esp_err_t httpd_resp_set_hdr(httpd_req_t *,const char *,const char *);
esp_err_t httpd_resp_sendstr(httpd_req_t *,const char *);
esp_err_t httpd_resp_send(httpd_req_t *,const char *,ssize_t);
esp_err_t httpd_req_async_handler_begin(httpd_req_t *,httpd_req_t **);
esp_err_t httpd_req_async_handler_complete(httpd_req_t *);
