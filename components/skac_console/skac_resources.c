// SPDX-License-Identifier: GPL-3.0-only
// Nonsecret runtime resource diagnostics (ADR-040, resource plan S0).
#include "skac_resources.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define EXITED_MAX 8u
#define NAME_SIZE configMAX_TASK_NAME_LEN
#define LOCAL_TASK "local-access"

typedef struct { char name[NAME_SIZE]; uint32_t unused; } stack_mark_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
// ponytail: fixed eight-name table; transient task names are few and stable.
static stack_mark_t s_exited[EXITED_MAX];
static uint32_t s_failures, s_local_failures, s_largest_failed;
static char s_last_failed_task[NAME_SIZE];

static void alloc_failed(size_t size, uint32_t caps, const char *function_name)
{
    (void)caps; (void)function_name;
    const bool isr = xPortInIsrContext();
    const char *task = isr ? "isr" : pcTaskGetName(NULL);
    portENTER_CRITICAL_SAFE(&s_lock);
    s_failures++;
    if (!isr && task && !strcmp(task, LOCAL_TASK))
        s_local_failures++;
    if (size > s_largest_failed)
        s_largest_failed = (uint32_t)size;
    strlcpy(s_last_failed_task, task ? task : "", sizeof(s_last_failed_task));
    portEXIT_CRITICAL_SAFE(&s_lock);
}

void skac_resources_init(void)
{
    heap_caps_register_failed_alloc_callback(alloc_failed);
}

static void note(const char *name, uint32_t unused)
{
    stack_mark_t *free_slot = NULL;
    for (size_t i = 0; i < EXITED_MAX; i++) {
        if (!s_exited[i].name[0]) {
            if (!free_slot) free_slot = &s_exited[i];
        } else if (!strncmp(s_exited[i].name, name, NAME_SIZE)) {
            if (unused < s_exited[i].unused) s_exited[i].unused = unused;
            return;
        }
    }
    if (free_slot) {
        strlcpy(free_slot->name, name, NAME_SIZE);
        free_slot->unused = unused;
    }
}

void skac_resources_task_exit(void)
{
    const uint32_t unused = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
    const char *name = pcTaskGetName(NULL);
    portENTER_CRITICAL(&s_lock);
    note(name, unused);
    portEXIT_CRITICAL(&s_lock);
}

static bool append(char *out, size_t size, size_t *used, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(out + *used, size - *used, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= size - *used) return false;
    *used += (size_t)n;
    return true;
}

// Task names are internal identifiers; replace anything that needs JSON escaping.
static void safe_name(char *out, const char *in)
{
    size_t i = 0;
    for (; i + 1 < NAME_SIZE && in[i]; i++)
        out[i] = (in[i] < 0x20 || in[i] == '"' || in[i] == '\\') ? '_' : in[i];
    out[i] = '\0';
}

// ponytail: named lookup instead of uxTaskGetSystemState, which would need
// CONFIG_FREERTOS_USE_TRACE_FACILITY. Unknown names are skipped; add new tasks here.
static const char *const k_tasks[] = {
    "local-access", "mqtt-output", "http-actions", "access-history", "touch-login",
    "touch-pair", "console_sse", "wifi_work", "dns_srv", "confirm-boot", "update-reboot",
    "httpd", "tcpip", "wifi", "mqtt_task", "nimble_host", "btController", "BTC_TASK",
    "sys_evt", "esp_timer", "Tmr Svc", "ipc0", "ipc1", "IDLE0", "IDLE1", "IDLE",
};

bool skac_resources_write_json(char *out, size_t size)
{
    stack_mark_t exited[EXITED_MAX];
    uint32_t failures, local_failures, largest;
    char last[NAME_SIZE];
    portENTER_CRITICAL(&s_lock);
    memcpy(exited, s_exited, sizeof(exited));
    failures = s_failures; local_failures = s_local_failures; largest = s_largest_failed;
    memcpy(last, s_last_failed_task, sizeof(last));
    portEXIT_CRITICAL(&s_lock);

    char name[NAME_SIZE];
    size_t used = 0;
    safe_name(name, last);
    bool ok = append(out, size, &used,
        "{\"alloc_failures\":%lu,\"alloc_failures_local\":%lu,\"largest_failed_alloc\":%lu,"
        "\"last_failed_task\":\"%s\",\"stack_unused_min\":{",
        (unsigned long)failures, (unsigned long)local_failures, (unsigned long)largest, name);
    bool comma = false;
    for (size_t t = 0; ok && t < sizeof(k_tasks) / sizeof(k_tasks[0]); t++) {
        TaskHandle_t task = xTaskGetHandle(k_tasks[t]);
        bool known = task != NULL;
        uint32_t unused = known ? (uint32_t)uxTaskGetStackHighWaterMark(task) : UINT32_MAX;
        for (size_t e = 0; e < EXITED_MAX; e++) {
            if (exited[e].name[0] && !strncmp(exited[e].name, k_tasks[t], NAME_SIZE)) {
                if (exited[e].unused < unused) unused = exited[e].unused;
                exited[e].name[0] = '\0';
                known = true;
            }
        }
        if (!known) continue;
        ok = append(out, size, &used, "%s\"%s\":%lu", comma ? "," : "", k_tasks[t], (unsigned long)unused);
        comma = true;
    }
    for (size_t e = 0; ok && e < EXITED_MAX; e++) {
        if (!exited[e].name[0]) continue;
        safe_name(name, exited[e].name);
        ok = append(out, size, &used, "%s\"%s\":%lu", comma ? "," : "", name, (unsigned long)exited[e].unused);
        comma = true;
    }
    return ok && append(out, size, &used, "}}");
}
