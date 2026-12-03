// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "skac_access.h"

// Expands only public numeric identifiers. Failure leaves an empty result.
bool access_expand_body(const char *input, char *out, size_t capacity,
                        skac_event_id_t event, uint32_t action_id);
// Calculate the expanded length without copying or allocating a body.
bool access_expand_length(const char *input, size_t capacity, skac_event_id_t event,
                          uint32_t action_id, size_t *length);
