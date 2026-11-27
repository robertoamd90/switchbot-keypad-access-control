// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_AUTH_WORKER_H
#define SKAC_AUTH_WORKER_H
#include "skac_auth.h"
#define SKAC_AUTH_WORKER_STACK_BYTES 8192u
// Native firmware-lifetime singleton: one owner task calls start/submit/take,
// never from ISR or local access task. Exactly one queued/running/uncollected
// derivation. No cancel/reset API: disconnect/timeout never frees a live slot.
// start requires initialized crypto; creates one static idle-priority task and
// two static one-item queues. No account, token, RNG, network or flash operation.
skac_result_t skac_auth_worker_start(void);
// Consumes/wipes BOTH inputs on EVERY path (no aliasing). On success the caller
// must retain its auth reservation until take + finish/ACK. Only a rejected,
// never-enqueued request permits immediate ACK by the owning coordinator.
skac_result_t skac_auth_worker_submit(skac_auth_job_t *job, skac_auth_password_t *password);
// Nonblocking. Clears out on failure/empty; success transfers a sensitive result
// which must go to auth_finish or be wiped after actual-worker ACK. A transport
// disconnect still requires the owner to drain completed work. No session minting.
skac_result_t skac_auth_worker_take(skac_auth_result_t *out);
#endif
