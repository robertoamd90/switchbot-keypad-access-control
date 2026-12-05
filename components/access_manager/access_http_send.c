// SPDX-License-Identifier: GPL-3.0-only
#include "access_http_send.h"
#include "access_settings.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "http_parser.h"
#include <string.h>

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static StaticSemaphore_t tls_gate_storage;
static SemaphoreHandle_t tls_gate;
void access_tls_gate_init(void) { if (!tls_gate) tls_gate = xSemaphoreCreateMutexStatic(&tls_gate_storage); }
bool access_tls_acquire(unsigned wait_ms) { return tls_gate && xSemaphoreTake(tls_gate, pdMS_TO_TICKS(wait_ms)) == pdTRUE; }
void access_tls_release(void) { xSemaphoreGive(tls_gate); }
bool access_tls_busy(void) { return tls_gate && xSemaphoreGetMutexHolder(tls_gate) != NULL; }
#else
void access_tls_gate_init(void) {}
bool access_tls_acquire(unsigned wait_ms) { (void)wait_ms; return true; }
void access_tls_release(void) {}
bool access_tls_busy(void) { return false; }
#endif

static bool set_headers(esp_http_client_handle_t client, char *headers)
{
    char *line = headers;
    while (*line) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *value = strchr(line, ':');
        if (!value || value == line) return false;
        *value++ = 0;
        while (*value == ' ' || *value == '\t') ++value;
        if (esp_http_client_set_header(client, line, value) != ESP_OK) return false;
        if (!next) break;
        line = next;
    }
    return true;
}

int access_http_send(const char *url, const char *method, char *headers,
                     const char *body, unsigned timeout_ms)
{
    // Match the native parser before init: its invalid-URL log includes the URL.
    struct http_parser_url parsed;
    http_parser_url_init(&parsed);
    if (http_parser_parse_url(url, strlen(url), 0, &parsed) ||
        !(parsed.field_set & (1u << UF_HOST)) || (parsed.field_set & (1u << UF_USERINFO)))
        return -1;
    const bool tls = strncmp(url, "https://", 8) == 0;
#if defined(ESP_PLATFORM) && !CONFIG_MBEDTLS_HAVE_TIME_DATE
    // Older development build caches may still disable certificate date checks.
    if (tls) return -1;
#endif
    if ((!tls && strncmp(url, "http://", 7)) || timeout_ms < 100 || timeout_ms > 10000)
        return -1;
    esp_http_client_method_t verb;
    if (!strcmp(method, "GET")) verb = HTTP_METHOD_GET;
    else if (!strcmp(method, "POST")) verb = HTTP_METHOD_POST;
    else if (!strcmp(method, "PUT")) verb = HTTP_METHOD_PUT;
    else if (!strcmp(method, "PATCH")) verb = HTTP_METHOD_PATCH;
    else if (!strcmp(method, "DELETE")) verb = HTTP_METHOD_DELETE;
    else return -1;
    // The pinned client packs its request line and the first header into
    // the same page. Include framing and the SDK's default User-Agent even
    // for a long URL with no custom headers.
    const size_t tx_needed = strlen(url) + strlen(headers) + 64u;
    const esp_http_client_config_t config = {
        .url = url, .method = verb, .timeout_ms = (int)timeout_ms,
        .crt_bundle_attach = tls ? esp_crt_bundle_attach : NULL,
        .disable_auto_redirect = true, .max_authorization_retries = -1,
        .buffer_size = 512,
        .buffer_size_tx = (int)(tx_needed > 512u ? tx_needed : 512u),
    };
    // Cloud setup calls are bounded by their own timeouts.
    if (tls && !access_tls_acquire(30000)) return -1;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        if (tls) access_tls_release();
        return -1;
    }
    int status = -1;
    const int size = (int)strlen(body);
    if (!set_headers(client, headers) || esp_http_client_open(client, size) != ESP_OK)
        goto done;
    // Complete partial writes on this connection only. Never resubmit the request.
    for (int sent = 0; sent < size;) {
        int n = esp_http_client_write(client, body + sent, size - sent);
        if (n <= 0) goto done;
        sent += n;
    }
    if (esp_http_client_fetch_headers(client) >= 0) {
        int code = esp_http_client_get_status_code(client);
        if (code >= 100 && code <= 599) status = code;
    }
done:
    esp_http_client_cleanup(client);
    if (tls) access_tls_release();
    return status;
}
