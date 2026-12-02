// SPDX-License-Identifier: GPL-3.0-only
#include "access_expand.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    skac_event_id_t id = {0xabc, 42};
    char out[128];
    assert(access_expand_body("{\"id\":\"${event_id}\",\"a\":${action_id},\"s\":${sequence},\"b\":\"${boot_id}\"}",
                              out, sizeof(out), id, 23));
    assert(!strcmp(out, "{\"id\":\"0000000000000abc-42\",\"a\":23,\"s\":42,\"b\":\"0000000000000abc\"}"));
    assert(access_expand_body("$$${sequence} $${literal} $", out, sizeof(out), id, 1));
    assert(!strcmp(out, "$42 ${literal} $"));
    assert(access_expand_body("${sequence}", out, 3, id, 0));
    assert(!access_expand_body("${sequence}", out, 2, id, 0) && !out[0]);
    assert(!access_expand_body("partial${pin}", out, sizeof(out), id, 0) && !out[0]);
    assert(!access_expand_body("${", out, sizeof(out), id, 0) && !out[0]);
    assert(access_expand_body("", out, 1, id, 0) && !out[0]);
    id.boot = id.sequence = UINT64_MAX;
    assert(access_expand_body("${event_id}", out, sizeof(out), id, 0));
    assert(!strcmp(out,"ffffffffffffffff-18446744073709551615"));
    return 0;
}
