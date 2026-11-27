// SPDX-License-Identifier: GPL-3.0-only
#include "skac_auth_worker.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
// This pthread shim executes the actual native adapter/control flow, NOT the
// FreeRTOS scheduler. It deliberately preserves stale queue bytes like FreeRTOS.
static QueueHandle_t queues[2];
static unsigned creates, fail_create;
static bool fail_task, corrupt_result, fail_receive, fail_send;
static StaticTask_t *task;
static TaskFunction_t task_function;
static void *task_parameter;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gate_condition = PTHREAD_COND_INITIALIZER;
static bool allowed;
QueueHandle_t xQueueCreateStatic(UBaseType_t count, UBaseType_t size, uint8_t *bytes, StaticQueue_t *q)
{
    assert(count == 1 && creates < 2);
    ++creates;
    if (creates == fail_create) return NULL;
    memset(q, 0, sizeof(*q)); q->bytes=bytes; q->size=size;
    assert(!pthread_mutex_init(&q->mutex, NULL));
    assert(!pthread_cond_init(&q->condition, NULL));
    queues[creates-1] = q;
    return q;
}
void vQueueDelete(QueueHandle_t q)
{
    assert(!pthread_mutex_destroy(&q->mutex));
    assert(!pthread_cond_destroy(&q->condition));
}
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t wait)
{
    assert(!pthread_mutex_lock(&q->mutex));
    while (q->full && wait) assert(!pthread_cond_wait(&q->condition, &q->mutex));
    if (q->full) { assert(!pthread_mutex_unlock(&q->mutex)); return 0; }
    if (q == queues[1] && fail_send) { assert(!pthread_mutex_unlock(&q->mutex)); return 0; }
    memcpy(q->bytes, item, q->size);
    if (q == queues[1] && corrupt_result) {
        skac_auth_result_t altered;
        memcpy(&altered, q->bytes, sizeof(altered)); altered.id ^= 1u;
        memcpy(q->bytes, &altered, sizeof(altered));
        skac_crypto_zero(&altered, sizeof(altered));
    }
    q->full = true;
    assert(!pthread_cond_broadcast(&q->condition));
    assert(!pthread_mutex_unlock(&q->mutex));
    return pdTRUE;
}
BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t wait)
{
    if (q == queues[0]) {
        assert(!pthread_mutex_lock(&gate));
        while (!allowed) assert(!pthread_cond_wait(&gate_condition, &gate));
        assert(!pthread_mutex_unlock(&gate));
    }
    assert(!pthread_mutex_lock(&q->mutex));
    while (!q->full && wait && !q->stop) assert(!pthread_cond_wait(&q->condition, &q->mutex));
    if (q->stop) { assert(!pthread_mutex_unlock(&q->mutex)); pthread_exit(NULL); }
    if (!q->full) { assert(!pthread_mutex_unlock(&q->mutex)); return 0; }
    memcpy(item, q->bytes, q->size); q->full = false;
    assert(!pthread_cond_broadcast(&q->condition));
    assert(!pthread_mutex_unlock(&q->mutex));
    return q == queues[0] && fail_receive ? 0 : pdTRUE;
}
void vTaskSuspend(TaskHandle_t suspended)
{
    (void)suspended;
    assert(fail_receive || fail_send);
    pthread_exit(NULL);
}
static void *thread_main(void *arg) { (void)arg; task_function(task_parameter); return NULL; }
TaskHandle_t xTaskCreateStatic(TaskFunction_t fn, const char *name, uint32_t bytes,
    void *parameter, UBaseType_t priority, StackType_t *stack, StaticTask_t *control)
{
    assert(bytes == SKAC_AUTH_WORKER_STACK_BYTES && priority == tskIDLE_PRIORITY && stack && name);
    if (fail_task) return NULL;
    task_function=fn; task_parameter=parameter; task=control;
    assert(!pthread_create(&task->thread, NULL, thread_main, NULL));
    return task;
}
static bool zero(const void *data, size_t n)
{
    const uint8_t *p=data;
    for (size_t i=0; i<n; ++i) if (p[i]) return false;
    return true;
}
static void open_gate(void)
{
    assert(!pthread_mutex_lock(&gate)); allowed=true;
    assert(!pthread_cond_broadcast(&gate_condition));
    assert(!pthread_mutex_unlock(&gate));
}
static void await_result(void)
{
    for (unsigned i=0; i<30000; ++i) {
        assert(!pthread_mutex_lock(&queues[1]->mutex));
        const bool full=queues[1]->full;
        assert(!pthread_mutex_unlock(&queues[1]->mutex));
        if (full) return;
        const struct timespec delay={.tv_sec=0, .tv_nsec=10000000};
        nanosleep(&delay,NULL);
    }
    assert(false && "result queue test timed out");
}
static skac_result_t collect(skac_auth_result_t *out)
{
    for (unsigned i=0; i<30000; ++i) {
        const skac_result_t r = skac_auth_worker_take(out);
        if (r != SKAC_NOT_FOUND) return r;
        const struct timespec delay={.tv_sec=0, .tv_nsec=10000000};
        nanosleep(&delay, NULL);
    }
    assert(false && "worker test timed out"); return SKAC_PROVIDER_ERROR;
}
static skac_result_t random_bytes(void *ctx, uint8_t out[32])
{
    uint8_t *counter=ctx; memset(out, ++*counter, 32); return SKAC_OK;
}
static skac_auth_password_t password(void)
{
    static const uint8_t text[]="public synthetic worker password";
    skac_auth_password_t p;
    assert(skac_auth_password_set(&p, text, sizeof(text)-1) == SKAC_AUTH_OK);
    return p;
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    skac_auth_result_t out;
    memset(&out, 1, sizeof(out));
    assert(skac_auth_worker_take(&out) == SKAC_PROVIDER_ERROR && zero(&out,sizeof(out)));
    if (!strcmp(argv[1], "input-fail")) fail_create=1;
    if (!strcmp(argv[1], "output-fail")) fail_create=2;
    if (!strcmp(argv[1], "task-fail")) fail_task=true;
    if (fail_create || fail_task) {
        assert(skac_auth_worker_start() == SKAC_PROVIDER_ERROR);
        assert(skac_auth_worker_start() == SKAC_PROVIDER_ERROR);
        for (unsigned i=0; i<creates; ++i) if (queues[i]) assert(zero(queues[i]->bytes,queues[i]->size));
        puts("worker startup failure stays closed"); return 0;
    }
    fail_receive = !strcmp(argv[1], "receive-fault");
    fail_send = !strcmp(argv[1], "send-fault");
    assert(fail_receive || fail_send || !strcmp(argv[1], "work"));
    assert(skac_crypto_init() == SKAC_OK);
    assert(skac_auth_worker_start() == SKAC_OK);
    assert(skac_auth_worker_start() == SKAC_CONFLICT);
    if (fail_receive || fail_send) {
        skac_auth_job_t failed_job={.id=1,.generation=1};
        skac_auth_password_t failed_password={0};
        assert(skac_auth_worker_submit(&failed_job,&failed_password) == SKAC_OK);
        open_gate();
        assert(collect(&out) == SKAC_PROVIDER_ERROR && zero(&out,sizeof(out)));
        assert(!pthread_join(task->thread,NULL));
        assert(skac_auth_worker_start() == SKAC_PROVIDER_ERROR);
        failed_job=(skac_auth_job_t){.id=2,.generation=2};
        assert(skac_auth_worker_submit(&failed_job,&failed_password) == SKAC_PROVIDER_ERROR);
        assert(zero(&failed_job,sizeof(failed_job)));
        vQueueDelete(queues[0]); vQueueDelete(queues[1]);
        puts("worker native queue failure stays closed"); return 0;
    }
    assert(skac_auth_worker_take(&out) == SKAC_NOT_FOUND && zero(&out,sizeof(out)));
    skac_auth_t auth; uint8_t rng=70;
    assert(skac_auth_init(&auth, 88, random_bytes, &rng) == SKAC_AUTH_OK);
    skac_auth_record_t record={.version=1,.iterations=SKAC_AUTH_ITERATIONS};
    memset(record.salt, 42, 32);
    // Public synthetic expected verifier independently computed with Python
    // hashlib.pbkdf2_hmac, not a stored secret or library mock.
    static const uint8_t expected[32]={0xeb,0x80,0xcb,0x0b,0x26,0x11,0x00,0x58,0xd8,0x55,0xe8,0x1b,0x13,0xcc,0x02,0x23,0xf6,0xf3,0x2d,0x72,0x15,0x26,0x1f,0x03,0xac,0xa8,0x50,0x30,0xfb,0x18,0x16,0x12};
    memcpy(record.verifier,expected,32);
    assert(skac_auth_load_record(&auth,&record) == SKAC_AUTH_OK);
    skac_auth_job_t job;
    assert(skac_auth_begin(&auth,0,&job) == SKAC_AUTH_OK);
    skac_auth_password_t p=password();
    assert(skac_auth_worker_submit(&job,&p) == SKAC_OK);
    assert(zero(&job,sizeof(job)) && zero(&p,sizeof(p)));
    assert(skac_auth_worker_take(&out) == SKAC_NOT_FOUND && zero(&out,sizeof(out)));
    // Queue/compute/awaiting collection all occupy the same slot.
    job=(skac_auth_job_t){.id=999,.generation=999}; p=password();
    assert(skac_auth_worker_submit(&job,&p) == SKAC_CONFLICT);
    assert(zero(&job,sizeof(job)) && zero(&p,sizeof(p)));
    open_gate();
    await_result();
    job=(skac_auth_job_t){.id=999,.generation=999}; p=password();
    assert(skac_auth_worker_submit(&job,&p) == SKAC_CONFLICT);
    assert(zero(&job,sizeof(job)) && zero(&p,sizeof(p)));
    assert(collect(&out) == SKAC_OK && out.status == SKAC_AUTH_OK);
    assert(skac_crypto_equal32(out.derived,expected));
    assert(zero(queues[0]->bytes,queues[0]->size) && zero(queues[1]->bytes,queues[1]->size));
    skac_auth_credentials_t credentials;
    assert(skac_auth_finish(&auth,&out,100,&credentials) == SKAC_AUTH_OK);
    assert(zero(&out,sizeof(out)) && !auth.job_active);
    // Revoke during a second actual KDF; completion cannot create a session.
    assert(skac_auth_begin(&auth,100,&job) == SKAC_AUTH_OK); p=password();
    assert(skac_auth_worker_submit(&job,&p) == SKAC_OK);
    skac_auth_revoke_all(&auth);
    assert(skac_auth_tick(&auth,SKAC_AUTH_JOB_MS+100) == SKAC_AUTH_OK);
    job=(skac_auth_job_t){.id=999,.generation=999}; p=password();
    assert(skac_auth_worker_submit(&job,&p) == SKAC_CONFLICT);
    assert(collect(&out) == SKAC_OK);
    assert(skac_auth_finish(&auth,&out,SKAC_AUTH_JOB_MS+100,&credentials) == SKAC_AUTH_EXPIRED);
    assert(zero(&credentials,sizeof(credentials)) && !auth.job_active);
    // Even rejected password input produces one collected completion, not more
    // work after timeout. Faulted IDs close the worker, never release a new slot.
    assert(skac_auth_begin(&auth,SKAC_AUTH_JOB_MS+100,&job) == SKAC_AUTH_OK);
    memset(&p,0,sizeof(p)); corrupt_result=true;
    assert(skac_auth_worker_submit(&job,&p) == SKAC_OK);
    assert(collect(&out) == SKAC_PROVIDER_ERROR && zero(&out,sizeof(out)));
    job=(skac_auth_job_t){.id=999,.generation=999}; p=password();
    assert(skac_auth_worker_submit(&job,&p) == SKAC_PROVIDER_ERROR);
    assert(zero(&job,sizeof(job)) && zero(&p,sizeof(p)));
    // Test-only shim teardown, NOT a production cancellation/reset API.
    assert(!pthread_mutex_lock(&queues[0]->mutex)); queues[0]->stop=true;
    assert(!pthread_cond_broadcast(&queues[0]->condition));
    assert(!pthread_mutex_unlock(&queues[0]->mutex));
    assert(!pthread_join(task->thread,NULL));
    vQueueDelete(queues[0]); vQueueDelete(queues[1]);
    puts("native worker adapter passed with pthread shim and actual KDF");
}
