// SPDX-License-Identifier: GPL-3.0-only
#include "skac_auth_worker.h"
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#if !configSUPPORT_STATIC_ALLOCATION || !configUSE_TIME_SLICING
#error "SKAC auth worker requires static allocation and idle-priority time slicing"
#endif

typedef struct { skac_auth_job_t job; skac_auth_password_t password; } request_t;
static StaticQueue_t input_control, output_control;
static uint8_t input_bytes[sizeof(request_t)], output_bytes[sizeof(skac_auth_result_t)];
static StaticTask_t task_control;
static StackType_t task_stack[SKAC_AUTH_WORKER_STACK_BYTES / sizeof(StackType_t)];
static QueueHandle_t input, output;
// Owner-only state; worker never reads/writes it. Queue operations synchronize
// item transfer. Storage wiping relies on this single-producer/single-owner rule.
static enum { NEVER_STARTED, RUNNING, FAILED } state;
static bool busy;
static atomic_bool worker_failed;
static uint64_t job_id, generation;

static void stop_failed(void)
{
    atomic_store(&worker_failed, true);
    for (;;) vTaskSuspend(NULL); // never retry or continue after a queue fault
}
static void worker(void *unused)
{
    (void)unused;
    for (;;) {
        request_t request = {0};
        if (xQueueReceive(input, &request, portMAX_DELAY) != pdTRUE) {
            skac_crypto_zero(&request, sizeof(request));
            stop_failed();
        }
        // Receive does not erase a queue's backing bytes. No second submit can
        // write them until the corresponding result is collected by the owner.
        skac_crypto_zero(input_bytes, sizeof(input_bytes));
        skac_auth_result_t result = {0};
        (void)skac_auth_work(&request.job, &request.password, &result);
        skac_crypto_zero(&request, sizeof(request));
        // Bounded one-item result storage. Only this worker produces results;
        // a stalled owner cannot cause more work or any local-access task wait.
        const BaseType_t sent = xQueueSend(output, &result, portMAX_DELAY);
        skac_crypto_zero(&result, sizeof(result));
        if (sent != pdTRUE) stop_failed();
    }
}
skac_result_t skac_auth_worker_start(void)
{
    if (state != NEVER_STARTED)
        return state == RUNNING && !atomic_load(&worker_failed) ? SKAC_CONFLICT : SKAC_PROVIDER_ERROR;
    state = FAILED; // never retry/replace partially initialized live objects
    input = xQueueCreateStatic(1, sizeof(request_t), input_bytes, &input_control);
    if (input) output = xQueueCreateStatic(1, sizeof(skac_auth_result_t), output_bytes, &output_control);
    if (!input || !output || !xTaskCreateStatic(worker, "skac_auth", SKAC_AUTH_WORKER_STACK_BYTES,
            NULL, tskIDLE_PRIORITY, task_stack, &task_control)) {
        if (input) vQueueDelete(input);
        if (output) vQueueDelete(output);
        input = NULL; output = NULL;
        skac_crypto_zero(input_bytes, sizeof(input_bytes));
        skac_crypto_zero(output_bytes, sizeof(output_bytes));
        return SKAC_PROVIDER_ERROR;
    }
    state = RUNNING;
    return SKAC_OK;
}
skac_result_t skac_auth_worker_submit(skac_auth_job_t *job, skac_auth_password_t *password)
{
    skac_result_t status = SKAC_INVALID;
    if (!job || !password || !job->id || !job->generation) goto done;
    if (state != RUNNING || atomic_load(&worker_failed)) { status = SKAC_PROVIDER_ERROR; goto done; }
    if (busy) { status = SKAC_CONFLICT; goto done; }
    request_t request = {.job=*job, .password=*password};
    if (xQueueSend(input, &request, 0) == pdTRUE) {
        busy = true; job_id = job->id; generation = job->generation;
        status = SKAC_OK;
    } else {
        state = FAILED;
        status = SKAC_PROVIDER_ERROR;
    }
    skac_crypto_zero(&request, sizeof(request));
 done:
    if (job) skac_crypto_zero(job, sizeof(*job));
    if (password) skac_crypto_zero(password, sizeof(*password));
    return status;
}
skac_result_t skac_auth_worker_take(skac_auth_result_t *out)
{
    if (!out) return SKAC_INVALID;
    skac_crypto_zero(out, sizeof(*out));
    if (state != RUNNING || atomic_load(&worker_failed)) return SKAC_PROVIDER_ERROR;
    if (!busy || xQueueReceive(output, out, 0) != pdTRUE) return SKAC_NOT_FOUND;
    skac_crypto_zero(output_bytes, sizeof(output_bytes));
    if (out->id != job_id || out->generation != generation) {
        state = FAILED; // no new work after an impossible queue/ownership fault
        skac_crypto_zero(out, sizeof(*out));
        return SKAC_PROVIDER_ERROR;
    }
    busy = false; job_id = 0; generation = 0;
    return SKAC_OK;
}
