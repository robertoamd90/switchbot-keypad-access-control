// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_EVENT_INTERNAL_H
#define SKAC_EVENT_INTERNAL_H
#include "skac_access.h"
// Internal evidence contract. Native Touch admission is explicit and accepts only
// a correctly verified manufacturer's LIMITED_NATIVE envelope; it never labels
// the two-byte tag/nonce scheme as AUTHENTICATED_FRESH. Intrinsic replay/tag
// limitations remain documented; this is not production deployment approval.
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
// V1 native composition only; public strict evaluation still rejects LIMITED_NATIVE.
skac_decision_t skac_access_evaluate_native(skac_access_t *,const skac_verified_event_t *,skac_action_plan_t *);
#endif
