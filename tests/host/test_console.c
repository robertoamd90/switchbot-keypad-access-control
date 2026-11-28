// SPDX-License-Identifier: GPL-3.0-only
// Independently authored SKAC tests; not imported from the upstream reference.
#include "skac_console.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static void *producer(void *context)
{
    (void)context;
    for (uint64_t i=0; i<100; ++i) assert(skac_console_emit(SKAC_DIAG_FOUNDATION_READY,1000+i));
    return NULL;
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
    assert(strstr(rows[0].text,"No saved access configuration") && cursor==2);
    for (unsigned i=0; i<SKAC_CONSOLE_MAX_LINES+3; ++i)
        assert(skac_console_emit(SKAC_DIAG_INPUT_REJECTED,100+i));
    cursor=1;
    assert(skac_console_get_since(&cursor,rows,100,&dropped)==SKAC_CONSOLE_READ_BATCH && dropped);
    assert(rows[0].seq==5 && cursor==13);
    for (size_t i=1; i<8; ++i) assert(rows[i].seq==rows[i-1].seq+1);
    cursor=UINT64_MAX;
    assert(skac_console_get_since(&cursor,rows,1,&dropped)==1 && dropped && rows[0].seq==5);
    cursor=0;
    assert(skac_console_get_since(&cursor,rows,1,&dropped)==1 && !dropped && rows[0].seq==5);
    uint64_t before=cursor;
    assert(skac_console_get_since(&cursor,NULL,1,&dropped)==0 && cursor==before && !dropped);
    pthread_t threads[4];
    for (size_t i=0; i<4; ++i) assert(pthread_create(&threads[i],NULL,producer,NULL)==0);
    for (size_t i=0; i<4; ++i) assert(pthread_join(threads[i],NULL)==0);
    cursor=0;
    size_t total=0;
    uint64_t previous=0;
    size_t n;
    while ((n=skac_console_get_since(&cursor,rows,8,&dropped))!=0) {
        assert(!dropped);
        for (size_t i=0; i<n; ++i) {
            if (previous) assert(rows[i].seq==previous+1);
            previous=rows[i].seq;
            assert(rows[i].code==SKAC_DIAG_FOUNDATION_READY);
            assert(memchr(rows[i].text,0,sizeof(rows[i].text)));
        }
        total+=n;
    }
    assert(total==SKAC_CONSOLE_MAX_LINES && previous==452);
    puts("PASS console: fixed messages, bounded retention/batches, cursor gaps, concurrent producers");
    return 0;
}
