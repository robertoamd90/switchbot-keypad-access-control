// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_TOUCH_H
#define SKAC_TOUCH_H
#include "skac_crypto.h"

// Diagnostic protocol only. NATIVE_PREFIX means a verified 16-bit native tag,
// NOT strong authentication, freshness proof or permission to actuate outputs.
typedef enum { SKAC_TOUCH_NONE, SKAC_TOUCH_PIN, SKAC_TOUCH_NFC,
               SKAC_TOUCH_FINGERPRINT, SKAC_TOUCH_LOCK } skac_touch_method_t;
typedef struct { skac_touch_method_t method; uint8_t reference; } skac_touch_event_t;
#define SKAC_TOUCH_FRAME_MAX 20u
// Rejection category only; never frame contents.
typedef enum { SKAC_TOUCH_REJECT_NONE, SKAC_TOUCH_REJECT_EXPIRED, SKAC_TOUCH_REJECT_ORDER,
               SKAC_TOUCH_REJECT_HEADER, SKAC_TOUCH_REJECT_LENGTH, SKAC_TOUCH_REJECT_LIMIT,
               SKAC_TOUCH_REJECT_AUTH_POLL, SKAC_TOUCH_REJECT_AUTH_ACTION,
               SKAC_TOUCH_REJECT_COMMAND,
               SKAC_TOUCH_REJECT_INTERNAL } skac_touch_reject_t;
typedef struct {
    uint8_t bytes[SKAC_TOUCH_FRAME_MAX];
    size_t length;
    bool recognized, reopened; // reopened: new opening after an action, same connection
    skac_touch_event_t event;
} skac_touch_reply_t;
typedef struct {
    uint8_t key[16], nonce[12], opening[20], previous[12], response[20];
    size_t previous_length, response_length;
    uint64_t deadline_ms;
    unsigned polls;
    skac_touch_reject_t reason;
    bool opened, action_seen, locked, rejected;
} skac_touch_session_t;

// A transport owns one context per connection. The keypad sends a following
// credential over its live connection: a new opening, then an action under the
// running counter. The 15 s deadline restarts at each verified action. No storage/network/output calls.
// Begin requires a newly generated random nonce, never a constant or old nonce.
void skac_touch_begin(skac_touch_session_t *session, const uint8_t key[16],
                      const uint8_t nonce[12], uint64_t now_ms);
void skac_touch_clear(skac_touch_session_t *session);
// A rejection poisons the context until disconnect/restart, emits no event,
// clears the reply and keeps only the rejection category in session->reason.
// Identical retries return cached replies with recognized=false.
skac_result_t skac_touch_receive(skac_touch_session_t *session,
    const uint8_t *frame, size_t length, uint64_t now_ms, skac_touch_reply_t *reply);

// Narrow native-wire GCM adapter: AES128, 96-bit nonce, empty AAD, 16-bit tag.
// Buffers must not alias. Plaintext is released ONLY after prefix verification.
// Output capacities are fixed at 16 bytes; errors clear both outputs.
skac_result_t skac_touch_seal(const uint8_t key[16], const uint8_t nonce[12],
    const uint8_t *plain, size_t length, uint8_t cipher[16], uint8_t tag[2]);
skac_result_t skac_touch_open(const uint8_t key[16], const uint8_t nonce[12],
    const uint8_t *cipher, size_t length, const uint8_t tag[2], uint8_t plain[16]);
#endif
