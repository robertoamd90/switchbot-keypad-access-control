// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_EVENT_INTERNAL_H
#define SKAC_EVENT_INTERNAL_H
#include "skac_access.h"
// Internal evidence contract, NOT a cryptographic primitive. No firmware
// protocol adapter is currently authorized to mint AUTHENTICATED_FRESH events.
// The two-byte native GCM tag/nonce-reuse scheme is explicitly insufficient.
// Host tests construct envelopes only as synthetic policy inputs.
typedef enum {
    SKAC_INTERNAL_UNVERIFIED = 0,
    SKAC_INTERNAL_REJECTED = 1,
    SKAC_INTERNAL_LIMITED_NATIVE = 2,
    SKAC_INTERNAL_AUTHENTICATED_FRESH = 3
} skac_internal_assurance_t;
struct skac_verified_event {
    skac_event_data_t data;
    skac_internal_assurance_t assurance;
};
#endif
