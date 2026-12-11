// SPDX-License-Identifier: GPL-3.0-only
// Independently authored synthetic wire cases; no copied bridge tests/captures.
#include "skac_touch.h"
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include "mbedtls/private/gcm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t key[16]={1,2,3,4}, nonce[12]={3,2,1,9};
static const uint8_t hello[8]={0x57,0,0,0,0x0f,0x21,3,0x88};
static const uint8_t action[8]={0x0f,0x4e,1,3,12,0x80,0x22,0};
static void request(const uint8_t iv[12], const uint8_t *plain, size_t length, uint8_t wire[20])
{
    uint8_t cipher[16], tag[2];
    assert(skac_touch_seal(key,iv,plain,length,cipher,tag)==SKAC_OK);
    memset(wire,0,20); wire[0]=0x57; wire[1]=0x88;
    memcpy(wire+2,tag,2); memcpy(wire+4,cipher,length);
}
static void start(skac_touch_session_t *session, skac_touch_reply_t *reply)
{
    skac_touch_begin(session,key,nonce,100);
    assert(skac_touch_receive(session,hello,8,100,reply)==SKAC_OK);
    assert(reply->length==20 && !reply->recognized && !memcmp(reply->bytes+4,nonce,12));
}
static void rejected(skac_touch_session_t *session, uint8_t *wire, size_t length)
{
    skac_touch_reply_t reply;
    memset(&reply,0xa5,sizeof(reply));
    assert(skac_touch_receive(session,wire,length,101,&reply)==SKAC_DENIED);
    const skac_touch_reply_t empty={0};
    assert(!memcmp(&reply,&empty,sizeof(reply)) && session->rejected);
    const uint8_t zero_key[16]={0};
    assert(!memcmp(session->key,zero_key,16));
}
int main(void)
{
    assert(skac_crypto_init()==SKAC_OK);
    // Execute the exact dependency's licensed AES-GCM known-answer suite.
    assert(mbedtls_gcm_self_test(0)==0);
    uint8_t cipher[16], tag[2], out[16], zeros[16]={0};
    assert(skac_touch_seal(key,nonce,action,8,cipher,tag)==SKAC_OK);
    assert(skac_touch_open(key,nonce,cipher,8,tag,out)==SKAC_OK && !memcmp(out,action,8));
    for (size_t i=0;i<2;i++) {
        tag[i]^=1; memset(out,0xa5,16);
        assert(skac_touch_open(key,nonce,cipher,8,tag,out)==SKAC_DENIED && !memcmp(out,zeros,16));
        tag[i]^=1;
    }
    cipher[0]^=1;
    assert(skac_touch_open(key,nonce,cipher,8,tag,out)==SKAC_DENIED && !memcmp(out,zeros,16));
    assert(skac_touch_open(key,nonce,cipher,17,tag,out)==SKAC_INVALID && !memcmp(out,zeros,16));
    skac_touch_session_t session;
    skac_touch_reply_t reply, first;
    uint8_t wire[20];
    start(&session,&reply); request(nonce,action,8,wire);
    assert(skac_touch_receive(&session,wire,12,101,&first)==SKAC_OK);
    assert(first.recognized && first.event.method==SKAC_TOUCH_FINGERPRINT && first.event.reference==0x22);
    assert(skac_touch_receive(&session,wire,12,102,&reply)==SKAC_OK && !reply.recognized);
    assert(reply.length==first.length && !memcmp(reply.bytes,first.bytes,first.length));
    uint8_t next_nonce[12]; memcpy(next_nonce,nonce,12); next_nonce[11]++;
    const uint8_t poll[4]={0x0f,0x4f,0x81,0}; request(next_nonce,poll,4,wire);
    assert(skac_touch_receive(&session,wire,8,103,&reply)==SKAC_OK && !reply.recognized && reply.length==18);
    start(&session,&reply); request(nonce,action,8,wire); wire[3]^=1; rejected(&session,wire,12);
    assert(session.reason==SKAC_TOUCH_REJECT_AUTH_ACTION);
    start(&session,&reply); request(nonce,action,8,wire); wire[1]=0xc6; rejected(&session,wire,12);
    assert(session.reason==SKAC_TOUCH_REJECT_HEADER);
    start(&session,&reply); request(nonce,poll,4,wire); rejected(&session,wire,8);
    assert(session.reason==SKAC_TOUCH_REJECT_ORDER);
    start(&session,&reply); uint8_t unknown[8]; memcpy(unknown,action,8); unknown[4]=0x10;
    request(nonce,unknown,8,wire); rejected(&session,wire,12);
    assert(session.reason==SKAC_TOUCH_REJECT_COMMAND);
    skac_touch_begin(&session,key,nonce,100); request(nonce,action,8,wire); rejected(&session,wire,12);
    start(&session,&reply); session.deadline_ms=101; rejected(&session,wire,12);
    assert(session.reason==SKAC_TOUCH_REJECT_EXPIRED);
    for (unsigned method=0;method<3;method++) {
        uint8_t body[8]; memcpy(body,action,8); body[4]=(uint8_t)(4+4*method);
        start(&session,&reply); request(nonce,body,8,wire);
        assert(skac_touch_receive(&session,wire,12,101,&reply)==SKAC_OK && reply.recognized);
    }
    start(&session,&reply); const uint8_t lock[8]={0x0f,0x4e,1,3,0,0,0,0}; request(nonce,lock,8,wire);
    assert(skac_touch_receive(&session,wire,12,101,&reply)==SKAC_OK && reply.event.method==SKAC_TOUCH_LOCK);
    uint8_t overflow[12]; memset(overflow,0xff,12); skac_touch_begin(&session,key,overflow,100);
    assert(skac_touch_receive(&session,hello,8,100,&reply)==SKAC_OK);
    request(overflow,action,8,wire); rejected(&session,wire,12);
    // Following credentials on the same connection, as seen in the field: a
    // new opening after an action is answered with the running counter and the
    // keypad continues with it. Each verified action restarts the deadline.
    {
        uint8_t c[12], first_wire[20], body[8]; memcpy(c,nonce,12); memcpy(body,action,8);
        const uint8_t state_poll[4]={0x0f,0x4f,0x81,0};
        start(&session,&reply); assert(!reply.reopened);
        for (unsigned i=0;i<10;i++) {
            const uint64_t t=100+i*10000u; // 10 actions over 90 s on one link
            if (i) {
                assert(skac_touch_receive(&session,hello,8,t,&reply)==SKAC_OK && reply.reopened &&
                       reply.length==20 && !memcmp(reply.bytes+4,c,12));
            }
            body[6]=(uint8_t)(0x30+i); request(c,body,8,wire);
            if (!i) memcpy(first_wire,wire,20);
            assert(skac_touch_receive(&session,wire,12,t+1,&reply)==SKAC_OK && reply.recognized &&
                   reply.event.reference==0x30+i && session.deadline_ms==t+15001);
            c[11]++; request(c,state_poll,4,wire);
            assert(skac_touch_receive(&session,wire,8,t+2,&reply)==SKAC_OK && !reply.recognized);
            c[11]++;
        }
        // Polls and openings do not extend an idle link.
        const uint64_t deadline=session.deadline_ms;
        uint8_t opening_copy[8]; memcpy(opening_copy,hello,8);
        assert(skac_touch_receive(&session,opening_copy,8,deadline-1,&reply)==SKAC_OK && session.deadline_ms==deadline);
        request(c,state_poll,4,wire);
        assert(skac_touch_receive(&session,wire,8,deadline,&reply)==SKAC_DENIED &&
               session.rejected && session.reason==SKAC_TOUCH_REJECT_EXPIRED);
        // An earlier action of the same connection cannot replay.
        start(&session,&reply); request(nonce,action,8,wire);
        assert(skac_touch_receive(&session,wire,12,101,&reply)==SKAC_OK);
        assert(skac_touch_receive(&session,hello,8,102,&reply)==SKAC_OK && reply.reopened);
        memcpy(c,nonce,12); c[11]++; body[6]=0x44; request(c,body,8,wire);
        assert(skac_touch_receive(&session,wire,12,103,&reply)==SKAC_OK && reply.recognized);
        rejected(&session,first_wire,12); assert(session.reason==SKAC_TOUCH_REJECT_AUTH_ACTION);
    }
    // Interleaved peers have distinct keys/nonces, retries and failure state.
    skac_touch_session_t peers[2];uint8_t peer_key[16]={9,8,7},peer_nonce[12]={8,7,6};
    skac_touch_begin(&peers[0],key,nonce,100);skac_touch_begin(&peers[1],peer_key,peer_nonce,100);
    assert(skac_touch_receive(&peers[0],hello,8,100,&reply)==SKAC_OK);
    assert(skac_touch_receive(&peers[1],hello,8,100,&reply)==SKAC_OK);
    request(nonce,action,8,wire);
    assert(skac_touch_receive(&peers[0],wire,12,101,&reply)==SKAC_OK && reply.recognized);
    rejected(&peers[1],wire,12); // another keypad's message cannot authorize here
    assert(skac_touch_receive(&peers[0],wire,12,102,&reply)==SKAC_OK && !reply.recognized);
    skac_touch_begin(&peers[1],peer_key,peer_nonce,100);
    assert(skac_touch_receive(&peers[1],hello,8,100,&reply)==SKAC_OK);
    uint8_t peer_cipher[16],peer_tag[2];
    assert(skac_touch_seal(peer_key,peer_nonce,action,8,peer_cipher,peer_tag)==SKAC_OK);
    memcpy(wire+2,peer_tag,2);memcpy(wire+4,peer_cipher,8);
    assert(skac_touch_receive(&peers[1],wire,12,102,&reply)==SKAC_OK && reply.recognized && reply.event.reference==0x22);
    skac_touch_clear(&peers[0]);
    assert(skac_touch_receive(&peers[1],wire,12,103,&reply)==SKAC_OK && !reply.recognized);
    skac_touch_clear(&peers[1]);skac_touch_clear(&session);
    puts("PASS Touch: real AES-GCM library KATs, tag rejection/cleanup, synthetic methods, retries, framing, order, timeout, wrap, following credentials on one connection, deadline per action; no physical claims");
    return 0;
}
