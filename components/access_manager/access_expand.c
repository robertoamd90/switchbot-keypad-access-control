// SPDX-License-Identifier: GPL-3.0-only
#include "access_expand.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

bool access_expand_body(const char *input, char *out, size_t capacity,
                        skac_event_id_t event, uint32_t action_id)
{
    if (!out || !capacity) return false;
    size_t written = 0;
    if (!input) goto failed;
    while (*input) {
        char number[40];
        const char *part = input;
        size_t length = 1;
        if (input[0] == '$' && input[1] == '$') {
            input += 2;
        } else if (input[0] == '$' && input[1] == '{') {
            if (strncmp(input, "${event_id}", 11) == 0) {
                snprintf(number, sizeof(number), "%016" PRIx64 "-%" PRIu64, event.boot, event.sequence);
                input += 11;
            } else if (strncmp(input, "${sequence}", 11) == 0) {
                snprintf(number, sizeof(number), "%" PRIu64, event.sequence);
                input += 11;
            } else if (strncmp(input, "${action_id}", 12) == 0) {
                snprintf(number, sizeof(number), "%" PRIu32, action_id);
                input += 12;
            } else if (strncmp(input, "${boot_id}", 10) == 0) {
                snprintf(number, sizeof(number), "%016" PRIx64, event.boot);
                input += 10;
            } else goto failed;
            part = number;
            length = strlen(number);
        } else ++input;
        if (length >= capacity - written) goto failed;
        memcpy(out + written, part, length);
        written += length;
    }
    out[written] = 0;
    return true;
failed:
    out[0] = 0;
    return false;
}
