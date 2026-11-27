// SPDX-License-Identifier: GPL-3.0-only
#include "skac_auth.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint64_t sequence; bool fail, repeat, zero; uint8_t previous[32]; } random_t;
static skac_result_t random_bytes(void *context, uint8_t out[32])
{
    // Deterministic state-test input ONLY; no claim of entropy/security quality.
    random_t *r=context;
    if (r->fail) return SKAC_PROVIDER_ERROR;
    if (r->zero) { memset(out,0,32); return SKAC_OK; }
    if (r->repeat) { memcpy(out,r->previous,32); return SKAC_OK; }
    ++r->sequence;
    for (size_t i=0;i<32;++i) out[i]=(uint8_t)(r->sequence+(uint64_t)i*7u);
    memcpy(r->previous,out,32);
    return SKAC_OK;
}
static bool zeroed(const void *p, size_t n)
{
    const uint8_t *bytes=p;
    for (size_t i=0;i<n;++i) if (bytes[i]) return false;
    return true;
}
static skac_auth_password_t password(const char *text)
{
    skac_auth_password_t p;
    assert(skac_auth_password_set(&p,(const uint8_t *)text,strlen(text))==SKAC_AUTH_OK);
    return p;
}
static skac_auth_record_t owner;
static const char *const synthetic_password="Synthetic fixture password 2031";

static void setup(skac_auth_t *a, random_t *r)
{
    *r=(random_t){.sequence=100};
    assert(skac_auth_init(a,99,random_bytes,r)==SKAC_AUTH_OK);
    assert(skac_auth_load_record(a,&owner)==SKAC_AUTH_OK);
}
static skac_auth_credentials_t state_login(skac_auth_t *a, uint64_t now)
{
    // Isolates SESSION policy: emulate only worker transport of the already
    // established expected result. This is NOT a password/crypto test.
    skac_auth_job_t job;
    assert(skac_auth_begin(a,now,&job)==SKAC_AUTH_OK);
    skac_auth_result_t result={.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,a->owner.verifier,32);
    skac_crypto_zero(&job,sizeof(job));
    skac_auth_credentials_t credentials;
    assert(skac_auth_finish(a,&result,now,&credentials)==SKAC_AUTH_OK);
    assert(zeroed(&result,sizeof(result)));
    return credentials;
}
static void test_passwords_and_record(void)
{
    skac_auth_password_t p;
    assert(skac_auth_password_set(&p,(const uint8_t *)"too short",9)==SKAC_AUTH_INVALID && zeroed(&p,sizeof(p)));
    uint8_t valid[30];
    for (size_t i=0;i<30;i+=2) { valid[i]=0xc3; valid[i+1]=0xa9; }
    assert(skac_auth_password_set(&p,valid,30)==SKAC_AUTH_OK); // 15 Unicode codepoints
    assert(skac_auth_password_set(&p,valid,28)==SKAC_AUTH_INVALID && zeroed(&p,sizeof(p)));
    uint8_t invalid[32]; memset(invalid,'x',sizeof(invalid));
    invalid[0]=0xc0; invalid[1]=0x80; // overlong NUL
    assert(skac_auth_password_set(&p,invalid,32)==SKAC_AUTH_INVALID);
    invalid[0]=0xed; invalid[1]=0xa0; invalid[2]=0x80; // surrogate
    assert(skac_auth_password_set(&p,invalid,32)==SKAC_AUTH_INVALID);
    invalid[0]=0xf4; invalid[1]=0x90; invalid[2]=0x80; invalid[3]=0x80; // beyond Unicode
    assert(skac_auth_password_set(&p,invalid,32)==SKAC_AUTH_INVALID);
    invalid[0]='x'; invalid[1]=0;
    assert(skac_auth_password_set(&p,invalid,32)==SKAC_AUTH_INVALID);
    assert(skac_auth_password_set(&p,valid,129)==SKAC_AUTH_INVALID); // reject before reading
    random_t r={0}; p=password(synthetic_password);
    assert(skac_auth_record_create(&p,random_bytes,&r,&owner)==SKAC_AUTH_OK);
    assert(zeroed(&p,sizeof(p)) && owner.iterations==600000 && owner.version==1);
    skac_auth_t a;
    assert(skac_auth_init(&a,99,random_bytes,&r)==SKAC_AUTH_OK && !a.ready);
    skac_auth_job_t no_owner;
    assert(skac_auth_begin(&a,0,&no_owner)==SKAC_AUTH_UNAVAILABLE);
    setup(&a,&r);
    skac_auth_record_t bad=owner; bad.iterations=599999;
    assert(skac_auth_load_record(&a,&bad)==SKAC_AUTH_INVALID && a.ready);
    bad=owner; bad.version=2;
    assert(skac_auth_load_record(&a,&bad)==SKAC_AUTH_INVALID);
    bad=owner; memset(bad.salt,0,32);
    assert(skac_auth_load_record(&a,&bad)==SKAC_AUTH_INVALID);
    p=password(synthetic_password); r.fail=true;
    assert(skac_auth_record_create(&p,random_bytes,&r,&bad)==SKAC_AUTH_UNAVAILABLE);
    assert(zeroed(&p,sizeof(p)) && zeroed(&bad,sizeof(bad)));
    r.fail=false; r.zero=true; p=password(synthetic_password);
    assert(skac_auth_record_create(&p,random_bytes,&r,&bad)==SKAC_AUTH_UNAVAILABLE);
    assert(zeroed(&p,sizeof(p)) && zeroed(&bad,sizeof(bad)));
}
static void test_real_worker(void)
{
    skac_auth_t a; random_t r; setup(&a,&r);
    skac_auth_job_t job;
    skac_auth_result_t result;
    skac_auth_credentials_t credentials;
    assert(skac_auth_begin(&a,0,&job)==SKAC_AUTH_OK);
    skac_auth_password_t p=password(synthetic_password);
    assert(skac_auth_work(&job,&p,&result)==SKAC_AUTH_OK);
    assert(zeroed(&job,sizeof(job)) && zeroed(&p,sizeof(p)));
    assert(skac_auth_finish(&a,&result,1,&credentials)==SKAC_AUTH_OK);
    assert(zeroed(&result,sizeof(result)) && !zeroed(credentials.token,32));
    assert(skac_auth_begin(&a,2,&job)==SKAC_AUTH_OK);
    p=password("A different synthetic password");
    assert(skac_auth_work(&job,&p,&result)==SKAC_AUTH_OK); // derived != expected
    assert(skac_auth_finish(&a,&result,3,&credentials)==SKAC_AUTH_DENIED);
    assert(zeroed(&result,sizeof(result)) && zeroed(&credentials,sizeof(credentials)));
    assert(skac_auth_begin(&a,4,&job)==SKAC_AUTH_OK);
    p=password(synthetic_password); job.iterations=1; // no test-vector bypass in auth worker
    assert(skac_auth_work(&job,&p,&result)==SKAC_AUTH_UNAVAILABLE);
    assert(skac_auth_finish(&a,&result,5,&credentials)==SKAC_AUTH_UNAVAILABLE && !a.ready);
}
static void test_sessions_and_grants(void)
{
    skac_auth_t a; random_t r; setup(&a,&r);
    skac_auth_credentials_t c=state_login(&a,100);
    assert(!skac_crypto_equal32(c.token,c.csrf));
    assert(!skac_crypto_equal32(c.token,a.sessions[0].token_hash));
    skac_auth_grant_t read, write;
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_READ,101,&read)==SKAC_AUTH_OK);
    skac_auth_session_info_t info;
    assert(skac_auth_session_info(&a,c.token,101,&info)==SKAC_AUTH_OK);
    assert(skac_crypto_equal32(info.csrf,c.csrf) && info.expires_ms==100+SKAC_AUTH_IDLE_MS);
    assert(a.sessions[0].interactive_ms==100); // page reload recovery doesn't keep idle alive
    assert(skac_auth_validate_grant(&a,&read,SKAC_AUTH_CHANGE,102)==SKAC_AUTH_DENIED);
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_CHANGE,103,&write)==SKAC_AUTH_DENIED);
    uint8_t wrong[32]={1};
    assert(skac_auth_authorize(&a,c.token,wrong,SKAC_AUTH_CHANGE,104,&write)==SKAC_AUTH_DENIED);
    assert(skac_auth_authorize(&a,c.token,c.csrf,SKAC_AUTH_CHANGE,105,&write)==SKAC_AUTH_OK);
    assert(skac_auth_validate_grant(&a,&write,SKAC_AUTH_CHANGE,106)==SKAC_AUTH_OK);
    assert(skac_auth_validate_grant(&a,&write,SKAC_AUTH_CHANGE,5105)==SKAC_AUTH_DENIED);
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_READ,6000,&read)==SKAC_AUTH_OK);
    assert(skac_auth_logout(&a,c.token,wrong,6001)==SKAC_AUTH_DENIED);
    assert(skac_auth_logout(&a,c.token,c.csrf,6002)==SKAC_AUTH_OK);
    assert(skac_auth_validate_grant(&a,&read,SKAC_AUTH_READ,6003)==SKAC_AUTH_DENIED);
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_READ,6004,&read)==SKAC_AUTH_DENIED);
    c=state_login(&a,10000);
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_READ,10001,&read)==SKAC_AUTH_OK);
    assert(skac_auth_tick(&a,910000)==SKAC_AUTH_OK);
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_READ,910000,&read)==SKAC_AUTH_DENIED); // polling didn't refresh idle
    c=state_login(&a,1000000);
    for (uint64_t now=1400000;now<4600000;now+=400000)
        assert(skac_auth_authorize(&a,c.token,c.csrf,SKAC_AUTH_CHANGE,now,&write)==SKAC_AUTH_OK);
    assert(skac_auth_authorize(&a,c.token,c.csrf,SKAC_AUTH_CHANGE,4600000,&write)==SKAC_AUTH_DENIED); // absolute expiry
}
static void test_worker_reservation_and_revocation(void)
{
    skac_auth_t a; random_t r; setup(&a,&r);
    skac_auth_job_t job, other;
    assert(skac_auth_begin(&a,0,&job)==SKAC_AUTH_OK);
    assert(skac_auth_begin(&a,1,&other)==SKAC_AUTH_BUSY);
    assert(skac_auth_tick(&a,SKAC_AUTH_JOB_MS)==SKAC_AUTH_OK && a.job_active && a.job_expired);
    assert(skac_auth_begin(&a,SKAC_AUTH_JOB_MS+1,&other)==SKAC_AUTH_BUSY); // timeout is not worker completion
    assert(skac_auth_worker_ack(&a,job.id+1,job.generation)==SKAC_AUTH_DENIED);
    skac_auth_result_t result={.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32);
    skac_auth_credentials_t credentials;
    assert(skac_auth_finish(&a,&result,SKAC_AUTH_JOB_MS+2,&credentials)==SKAC_AUTH_EXPIRED);
    assert(!a.job_active && zeroed(&credentials,sizeof(credentials)));
    assert(skac_auth_begin(&a,SKAC_AUTH_JOB_MS+3,&job)==SKAC_AUTH_OK);
    assert(skac_auth_load_record(&a,&owner)==SKAC_AUTH_OK); // generation changes while worker owns salt snapshot
    assert(skac_auth_begin(&a,SKAC_AUTH_JOB_MS+4,&other)==SKAC_AUTH_BUSY);
    result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32);
    assert(skac_auth_finish(&a,&result,SKAC_AUTH_JOB_MS+5,&credentials)==SKAC_AUTH_EXPIRED);
    assert(!a.job_active);
    skac_auth_credentials_t c=state_login(&a,SKAC_AUTH_JOB_MS+6);
    skac_auth_grant_t grant;
    assert(skac_auth_authorize(&a,c.token,c.csrf,SKAC_AUTH_CHANGE,SKAC_AUTH_JOB_MS+7,&grant)==SKAC_AUTH_OK);
    skac_auth_revoke_all(&a);
    assert(skac_auth_validate_grant(&a,&grant,SKAC_AUTH_CHANGE,SKAC_AUTH_JOB_MS+8)==SKAC_AUTH_DENIED);
    assert(skac_auth_authorize(&a,c.token,NULL,SKAC_AUTH_READ,SKAC_AUTH_JOB_MS+9,&grant)==SKAC_AUTH_DENIED);
}
static void test_limits_and_failures(void)
{
    skac_auth_t a; random_t r; setup(&a,&r);
    skac_auth_job_t job;
    for (uint64_t i=0;i<5;++i) {
        assert(skac_auth_begin(&a,i,&job)==SKAC_AUTH_OK);
        assert(skac_auth_worker_ack(&a,job.id,job.generation)==SKAC_AUTH_OK);
    }
    assert(skac_auth_begin(&a,5,&job)==SKAC_AUTH_RATE_LIMITED && zeroed(&job,sizeof(job)));
    assert(skac_auth_begin(&a,60000,&job)==SKAC_AUTH_OK);
    assert(skac_auth_worker_ack(&a,job.id,job.generation)==SKAC_AUTH_OK);
    setup(&a,&r);
    for (uint64_t i=0;i<4;++i) (void)state_login(&a,i);
    assert(skac_auth_begin(&a,5,&job)==SKAC_AUTH_FULL);
    assert(skac_auth_tick(&a,4)==SKAC_AUTH_CLOCK_ERROR && !a.ready);
    setup(&a,&r); assert(skac_auth_begin(&a,0,&job)==SKAC_AUTH_OK);
    skac_auth_result_t result={.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32); r.fail=true;
    skac_auth_credentials_t c;
    assert(skac_auth_finish(&a,&result,1,&c)==SKAC_AUTH_UNAVAILABLE && !a.ready && zeroed(&c,sizeof(c)));
    setup(&a,&r); (void)state_login(&a,0); assert(skac_auth_begin(&a,1,&job)==SKAC_AUTH_OK);
    result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32); r.zero=true;
    assert(skac_auth_finish(&a,&result,2,&c)==SKAC_AUTH_UNAVAILABLE && !a.ready && !a.sessions[0].used);
    setup(&a,&r); (void)state_login(&a,0); assert(skac_auth_begin(&a,1,&job)==SKAC_AUTH_OK);
    result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32); r.repeat=true;
    assert(skac_auth_finish(&a,&result,2,&c)==SKAC_AUTH_UNAVAILABLE && !a.ready); // equal token/CSRF indicates broken provider
    setup(&a,&r); (void)state_login(&a,0); assert(skac_auth_begin(&a,1,&job)==SKAC_AUTH_OK);
    result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32); r.sequence=100; // regenerate previous pair, internally distinct
    assert(skac_auth_finish(&a,&result,2,&c)==SKAC_AUTH_UNAVAILABLE && !a.ready);
    for (uint64_t sequence=99;sequence<=101;sequence+=2) {
        setup(&a,&r); (void)state_login(&a,0);
        assert(skac_auth_begin(&a,1,&job)==SKAC_AUTH_OK);
        result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
        memcpy(result.derived,owner.verifier,32); r.sequence=sequence;
        assert(skac_auth_finish(&a,&result,2,&c)==SKAC_AUTH_UNAVAILABLE && !a.ready); // token/CSRF cross-role collision
    }
    setup(&a,&r); assert(skac_auth_begin(&a,0,&job)==SKAC_AUTH_OK);
    result=(skac_auth_result_t){.id=job.id+1,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32);
    assert(skac_auth_finish(&a,&result,1,&c)==SKAC_AUTH_DENIED && a.job_active);
    result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32);
    assert(skac_auth_finish(&a,&result,2,NULL)==SKAC_AUTH_INVALID && !a.job_active);
    assert(zeroed(&result,sizeof(result))); // canceled output still acknowledges finished worker
    setup(&a,&r); assert(skac_auth_begin(&a,UINT64_MAX-SKAC_AUTH_ABSOLUTE_MS+1,&job)==SKAC_AUTH_OK);
    result=(skac_auth_result_t){.id=job.id,.generation=job.generation,.status=SKAC_AUTH_OK};
    memcpy(result.derived,owner.verifier,32);
    assert(skac_auth_finish(&a,&result,UINT64_MAX-SKAC_AUTH_ABSOLUTE_MS+1,&c)==SKAC_AUTH_UNAVAILABLE && !a.ready);
}
int main(void)
{
    assert(skac_crypto_init()==SKAC_OK);
    test_passwords_and_record(); test_real_worker(); test_sessions_and_grants();
    test_worker_reservation_and_revocation(); test_limits_and_failures();
    skac_crypto_zero(&owner,sizeof(owner));
    puts("PASS auth: real KDF worker, strict passwords, bounded sessions/rate/jobs, CSRF, expiry/revocation and cleanup");
    return 0;
}
