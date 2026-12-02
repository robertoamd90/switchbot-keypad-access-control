// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
typedef struct mock_client *esp_http_client_handle_t;
typedef struct {const char *url; int method; int (*crt_bundle_attach)(void *); int timeout_ms,buffer_size,buffer_size_tx,max_authorization_retries; bool disable_auto_redirect;} esp_http_client_config_t;
typedef enum { HTTP_METHOD_GET, HTTP_METHOD_POST, HTTP_METHOD_PUT, HTTP_METHOD_PATCH, HTTP_METHOD_DELETE } esp_http_client_method_t;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *configuration);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t,const char *,const char *);
esp_err_t esp_http_client_open(esp_http_client_handle_t,int);
int esp_http_client_write(esp_http_client_handle_t,const char *,int);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t);
int esp_http_client_get_status_code(esp_http_client_handle_t);
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t);
int esp_http_client_read(esp_http_client_handle_t,char *,int);
esp_err_t esp_http_client_close(esp_http_client_handle_t);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t);
