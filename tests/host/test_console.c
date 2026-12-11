// SPDX-License-Identifier: GPL-3.0-only
// Independently authored SKAC tests; not imported from the upstream reference.
#include "skac_console.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char *const expected_text[] = {
    [SKAC_DIAG_CONFIG_MISSING] = "No saved access configuration",
    [SKAC_DIAG_CONFIG_REJECTED] = "Configuration rejected; outputs disabled",
    [SKAC_DIAG_STORAGE_UNAVAILABLE] = "Configuration storage unavailable; outputs disabled",
    [SKAC_DIAG_HARDWARE_UNCONFIRMED] = "Hardware unconfirmed or unsafe; outputs disabled",
    [SKAC_DIAG_FOUNDATION_READY] = "Local access services ready",
    [SKAC_DIAG_OUTPUT_FAULT] = "Output provider fault; executor disarmed",
    [SKAC_DIAG_INPUT_REJECTED] = "Input rejected by validation policy",
    [SKAC_DIAG_NETWORK_UNAVAILABLE] = "Network unavailable",
    [SKAC_DIAG_MQTT_DROPPED] = "Optional MQTT notification dropped",
    [SKAC_DIAG_CRYPTO_CHECK_FAILED] = "Cryptographic startup check failed; service disabled",
    [SKAC_DIAG_CRYPTO_CHECK_PASSED] = "Cryptographic primitive startup check completed",
    [SKAC_DIAG_CONFIG_SAVED] = "Access configuration saved",
    [SKAC_DIAG_KEYPAD_ASSOCIATED] = "Keypad association saved",
    [SKAC_DIAG_KEYPAD_EVENT_RECEIVED] = "Verified keypad event received",
    [SKAC_DIAG_OTA_STARTED] = "Firmware update started; outputs inactive",
    [SKAC_DIAG_OTA_FAILED] = "Firmware update failed; current image retained",
    [SKAC_DIAG_OTA_STAGED] = "Firmware update staged",
    [SKAC_DIAG_TOUCH_REJECT_EXPIRED] = "Keypad frame rejected: connection time limit reached",
    [SKAC_DIAG_TOUCH_REJECT_ORDER] = "Keypad frame rejected: unexpected in this exchange step",
    [SKAC_DIAG_TOUCH_REJECT_HEADER] = "Keypad frame rejected: unrecognized header",
    [SKAC_DIAG_TOUCH_REJECT_LENGTH] = "Keypad frame rejected: unexpected length",
    [SKAC_DIAG_TOUCH_REJECT_LIMIT] = "Keypad poll rejected: poll limit reached",
    [SKAC_DIAG_TOUCH_REJECT_AUTH_POLL] = "Keypad poll rejected: authentication failed",
    [SKAC_DIAG_TOUCH_REJECT_AUTH_ACTION] = "Keypad action rejected: authentication failed",
    [SKAC_DIAG_TOUCH_REJECT_COMMAND] = "Keypad frame rejected: unsupported command",
    [SKAC_DIAG_TOUCH_REJECT_INTERNAL] = "Keypad frame rejected: internal error",
};

enum { PRODUCERS = 4, EVENTS_PER_PRODUCER = 256 };
static atomic_uint started, finished;
static atomic_bool first_read;

static skac_diagnostic_code_t code_for(uint64_t timestamp)
{
    return (skac_diagnostic_code_t)(1 + timestamp % (SKAC_DIAG_COUNT - 1));
}

static void check_message(const skac_console_line_t *row, skac_diagnostic_code_t code)
{
    const char *message = expected_text[code];
    const size_t length = strlen(message);
    assert(row->code == code);
    assert(memcmp(row->text, message, length) == 0);
    for (size_t i = length; i < sizeof(row->text); ++i) assert(row->text[i] == '\0');
}

static void *producer(void *context)
{
    const uint64_t base = 1000 + *(const unsigned *)context * EVENTS_PER_PRODUCER;
    assert(skac_console_emit(code_for(base), base));
    atomic_fetch_add(&started, 1);
    while (!atomic_load(&first_read)) sched_yield();
    for (uint64_t i = 1; i < EVENTS_PER_PRODUCER; ++i)
        assert(skac_console_emit(code_for(base + i), base + i));
    atomic_fetch_add(&finished, 1);
    return NULL;
}

static void check_producer_row(const skac_console_line_t *row)
{
    assert(row->monotonic_ms >= 1000 && row->monotonic_ms < 1000 + PRODUCERS * EVENTS_PER_PRODUCER);
    check_message(row, code_for(row->monotonic_ms));
}

int main(void)
{
    skac_console_line_t rows[SKAC_CONSOLE_READ_BATCH];
    uint64_t cursor=0;
    bool dropped=true;
    assert(skac_console_get_since(&cursor,rows,8,&dropped)==0 && !dropped && cursor==1);
    assert(!skac_console_emit(SKAC_DIAG_UNKNOWN,0));
    assert(!skac_console_emit(SKAC_DIAG_COUNT,0));
    assert(!skac_console_emit((skac_diagnostic_code_t)-1,0));
    assert(skac_console_emit(SKAC_DIAG_CONFIG_MISSING,42));
    assert(skac_console_get_since(&cursor,rows,8,&dropped)==1 && !dropped);
    assert(rows[0].seq==1 && rows[0].monotonic_ms==42 && rows[0].code==SKAC_DIAG_CONFIG_MISSING);
    check_message(&rows[0], SKAC_DIAG_CONFIG_MISSING);
    assert(cursor==2);
    for (unsigned code = 1; code < SKAC_DIAG_COUNT; ++code)
        assert(skac_console_emit((skac_diagnostic_code_t)code, code));
    for (unsigned code = 1; code < SKAC_DIAG_COUNT; ++code) {
        memset(&rows[0], 0xA5, sizeof(rows[0]));
        assert(skac_console_get_since(&cursor, rows, 1, &dropped) == 1 && !dropped);
        assert(rows[0].seq == code + 1 && rows[0].monotonic_ms == code);
        check_message(&rows[0], (skac_diagnostic_code_t)code);
    }
    const uint64_t oldest = cursor + 3;
    for (unsigned i=0; i<SKAC_CONSOLE_MAX_LINES+3; ++i)
        assert(skac_console_emit(SKAC_DIAG_INPUT_REJECTED,100+i));
    cursor=1;
    assert(skac_console_get_since(&cursor,rows,100,&dropped)==SKAC_CONSOLE_READ_BATCH && dropped);
    assert(rows[0].seq==oldest && cursor==oldest + SKAC_CONSOLE_READ_BATCH);
    for (size_t i=1; i<8; ++i) assert(rows[i].seq==rows[i-1].seq+1);
    for (size_t i = 0; i < SKAC_CONSOLE_READ_BATCH; ++i) {
        assert(rows[i].monotonic_ms == 103 + i);
        check_message(&rows[i], SKAC_DIAG_INPUT_REJECTED);
    }
    cursor=UINT64_MAX;
    assert(skac_console_get_since(&cursor,rows,1,&dropped)==1 && dropped && rows[0].seq==oldest);
    cursor=0;
    assert(skac_console_get_since(&cursor,rows,1,&dropped)==1 && !dropped && rows[0].seq==oldest);
    uint64_t before=cursor;
    assert(skac_console_get_since(&cursor,NULL,1,&dropped)==0 && cursor==before && !dropped);
    cursor = oldest + SKAC_CONSOLE_MAX_LINES;
    const uint64_t first_producer_seq = cursor;
    pthread_t threads[PRODUCERS];
    unsigned producer_ids[PRODUCERS];
    for (unsigned i = 0; i < PRODUCERS; ++i) {
        producer_ids[i] = i;
        assert(pthread_create(&threads[i], NULL, producer, &producer_ids[i]) == 0);
    }
    while (atomic_load(&started) != PRODUCERS) sched_yield();
    assert(skac_console_get_since(&cursor, rows, SKAC_CONSOLE_READ_BATCH, &dropped) == PRODUCERS && !dropped);
    atomic_store(&first_read, true);
    for (size_t i = 0; i < PRODUCERS; ++i) check_producer_row(&rows[i]);
    while (atomic_load(&finished) != PRODUCERS) {
        const uint64_t next = cursor;
        const size_t n = skac_console_get_since(&cursor, rows, SKAC_CONSOLE_READ_BATCH, &dropped);
        if (n == 0) {
            assert(!dropped && cursor == next);
            sched_yield();
            continue;
        }
        assert(dropped ? rows[0].seq > next : rows[0].seq == next);
        for (size_t i = 0; i < n; ++i) {
            assert(rows[i].seq == rows[0].seq + i);
            check_producer_row(&rows[i]);
        }
        assert(cursor == rows[0].seq + n);
    }
    for (size_t i = 0; i < PRODUCERS; ++i) assert(pthread_join(threads[i], NULL) == 0);
    cursor=0;
    size_t total=0;
    uint64_t previous=0;
    size_t n;
    while ((n=skac_console_get_since(&cursor,rows,8,&dropped))!=0) {
        assert(!dropped);
        for (size_t i=0; i<n; ++i) {
            if (previous) assert(rows[i].seq==previous+1);
            previous=rows[i].seq;
            check_producer_row(&rows[i]);
        }
        total+=n;
    }
    assert(total == SKAC_CONSOLE_MAX_LINES && previous == first_producer_seq + PRODUCERS * EVENTS_PER_PRODUCER - 1);
    puts("PASS console: exact messages, bounded retention/batches, cursor gaps, concurrent emit/read");
    return 0;
}
