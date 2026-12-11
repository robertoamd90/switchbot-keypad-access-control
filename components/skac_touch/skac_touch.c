// SPDX-License-Identifier: GPL-3.0-only
#include "skac_touch.h"
#include <string.h>

static const uint8_t opening[8]={0x57,0,0,0,0x0f,0x21,3,0x88};

void skac_touch_clear(skac_touch_session_t *session)
{
    if (session) skac_crypto_zero(session,sizeof(*session));
}
void skac_touch_begin(skac_touch_session_t *session, const uint8_t key[16],
                      const uint8_t nonce[12], uint64_t now_ms)
{
    if (!session) return;
    skac_touch_clear(session);
    if (!key || !nonce || now_ms>UINT64_MAX-15000) {
        session->rejected=true; session->reason=SKAC_TOUCH_REJECT_INTERNAL; return;
    }
    memcpy(session->key,key,16);
    memcpy(session->nonce,nonce,12);
    session->deadline_ms=now_ms+15000; // SKAC bound, not a device specification.
    session->opening[0]=1;
    session->opening[2]=1;
    memcpy(session->opening+4,nonce,12);
}
static skac_result_t reject(skac_touch_session_t *session, skac_touch_reply_t *reply,
                            skac_touch_reject_t reason)
{
    skac_touch_clear(session);
    session->rejected=true;
    session->reason=reason;
    memset(reply,0,sizeof(*reply));
    return SKAC_DENIED;
}
static bool decode(const uint8_t plain[16], skac_touch_event_t *event)
{
    static const uint8_t command[4]={0x0f,0x4e,1,3};
    if (memcmp(plain,command,4)) return false;
    if (!plain[4] && !plain[5] && !plain[6] && !plain[7]) {
        event->method=SKAC_TOUCH_LOCK;
        return true;
    }
    if (plain[5]!=0x80) return false;
    switch (plain[4]) {
        case 4: event->method=SKAC_TOUCH_PIN; break;
        case 8: event->method=SKAC_TOUCH_NFC; break;
        case 12: event->method=SKAC_TOUCH_FINGERPRINT; break;
        default: return false;
    }
    event->reference=plain[6]; // Keep raw identifier. No slot/person heuristic.
    return true;
}
skac_result_t skac_touch_receive(skac_touch_session_t *session,
    const uint8_t *frame, size_t length, uint64_t now_ms, skac_touch_reply_t *reply)
{
    if (reply) memset(reply,0,sizeof(*reply));
    if (!session || !reply) return SKAC_INVALID;
    if (!frame) return reject(session,reply,SKAC_TOUCH_REJECT_INTERNAL);
    if (session->rejected) return reject(session,reply,session->reason);
    if (now_ms>=session->deadline_ms) return reject(session,reply,SKAC_TOUCH_REJECT_EXPIRED);
    if (length==sizeof(opening) && !memcmp(frame,opening,sizeof(opening))) {
        // Field data: on a following credential the keypad sends a new opening
        // on the same connection but keeps the running counter. Answer with
        // the next unused counter nonce, so the exchange simply continues.
        if (session->action_seen) {
            memcpy(session->opening+4,session->nonce,12);
            reply->reopened=true;
        }
        session->opened=true;
        memcpy(reply->bytes,session->opening,20);
        reply->length=20;
        return SKAC_OK;
    }
    if (!session->opened) return reject(session,reply,SKAC_TOUCH_REJECT_ORDER);
    if (length<4 || length>12 || frame[0]!=0x57 || frame[1]!=0x88)
        return reject(session,reply,SKAC_TOUCH_REJECT_HEADER);
    if (session->previous_length==length && !memcmp(frame,session->previous,length)) {
        memcpy(reply->bytes,session->response,session->response_length);
        reply->length=session->response_length;
        return SKAC_OK;
    }
    // 12 bytes carry an action, 8 bytes a state poll after an action.
    const bool action=length==12;
    if (!action && length!=8) return reject(session,reply,SKAC_TOUCH_REJECT_LENGTH);
    if (!action && !session->action_seen) return reject(session,reply,SKAC_TOUCH_REJECT_ORDER);
    if (!action && session->polls>=8)
        return reject(session,reply,SKAC_TOUCH_REJECT_LIMIT);
    uint8_t plain[16]={0};
    skac_result_t result=skac_touch_open(session->key,session->nonce,frame+4,length-4,frame+2,plain);
    skac_touch_event_t event={0};
    const bool valid=result==SKAC_OK && (action ? decode(plain,&event) :
        plain[0]==0x0f && plain[1]==0x4f && plain[2]==0x81);
    skac_crypto_zero(plain,sizeof(plain));
    if (result!=SKAC_OK)
        return reject(session,reply,action ? SKAC_TOUCH_REJECT_AUTH_ACTION : SKAC_TOUCH_REJECT_AUTH_POLL);
    if (!valid) return reject(session,reply,SKAC_TOUCH_REJECT_COMMAND);
    // Native responses contain representative mechanical telemetry, not a claim
    // about the physical door. Diagnostic state follows the recognized command.
    const bool locked=action ? event.method==SKAC_TOUCH_LOCK : session->locked;
    uint8_t body[16]={0};
    size_t body_length;
    if (action) {
        body[0]=locked ? 0x96 : 0x9e; body[1]=0xa4; body[2]=0x7f; body[3]=0x7f;
        body_length=5;
    } else {
        body[0]=locked ? 0x86 : 0x94; body[1]=8; body[2]=0x86; body[3]=0x56;
        body[8]=locked ? 0 : 0x40; body[9]=locked ? 0x7c : 9; body[10]=locked ? 8 : 5;
        body_length=14;
    }
    uint8_t ciphertext[16], tag[2];
    result=skac_touch_seal(session->key,session->nonce,body,body_length,ciphertext,tag);
    skac_crypto_zero(body,sizeof(body));
    if (result!=SKAC_OK) return reject(session,reply,SKAC_TOUCH_REJECT_INTERNAL);
    // Big-endian counter; wrap invalidates the session before dispatch.
    bool incremented=false;
    for (size_t i=12;i>0;--i) { if (++session->nonce[i-1]) { incremented=true; break; } }
    if (!incremented) { skac_crypto_zero(ciphertext,sizeof(ciphertext)); return reject(session,reply,SKAC_TOUCH_REJECT_INTERNAL); }
    reply->bytes[0]=1; reply->bytes[1]=0x88;
    memcpy(reply->bytes+2,tag,2);
    memcpy(reply->bytes+4,ciphertext,body_length);
    skac_crypto_zero(ciphertext,sizeof(ciphertext));
    reply->length=body_length+4;
    reply->recognized=action;
    reply->event=event;
    // Only a verified action extends the link: idle links still expire.
    if (action) { session->polls=0; if (now_ms<=UINT64_MAX-15000) session->deadline_ms=now_ms+15000; } else ++session->polls;
    session->action_seen=true;
    session->locked=locked;
    memcpy(session->previous,frame,length); session->previous_length=length;
    memcpy(session->response,reply->bytes,reply->length); session->response_length=reply->length;
    return SKAC_OK;
}
