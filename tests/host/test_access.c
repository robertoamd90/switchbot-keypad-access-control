// SPDX-License-Identifier: GPL-3.0-only
#include "skac_access.h"
#include "skac_event_internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static skac_access_policy_t base_policy(void)
{
    skac_access_policy_t p = {0};
    p.hardware_generation = 5;
    p.output_count = 2;
    p.credential_count = 1;
    p.credentials[0] = (skac_credential_t){.id=11,
        .key={.keypad=7,.pairing_generation=3,.method=SKAC_METHOD_FINGERPRINT,.device_reference=0},
        .enabled=true};
    strcpy(p.credentials[0].label,"Owner");
    p.action_count = 3;
    p.actions[0] = (skac_action_t){.id=10,.kind=SKAC_ACTION_PULSE,.output_index=0,.pulse_ms=250};
    p.actions[1] = (skac_action_t){.id=20,.kind=SKAC_ACTION_MQTT,.mqtt_reference=4};
    p.actions[2] = (skac_action_t){.id=30,.kind=SKAC_ACTION_SET_INACTIVE,.output_index=1};
    // ADR-045: the credential references profile slot 1; slot 2 stays unused.
    p.credentials[0].profile = 1;
    p.profiles[0] = (skac_profile_t){.name="Owner profile",.action_count=2,.action_ids={10,20}};
    return p;
}
static skac_verified_event_t event_at(uint64_t sequence)
{
    return (skac_verified_event_t){.data={.id={.boot=99,.sequence=sequence},
        .credential={.keypad=7,.pairing_generation=3,.method=SKAC_METHOD_FINGERPRINT,.device_reference=0},
        .kind=SKAC_EVENT_CREDENTIAL,.session_generation=1,.monotonic_ms=100+sequence},
        .assurance=SKAC_INTERNAL_AUTHENTICATED_FRESH};
}
static void setup(skac_access_t *core, const skac_access_policy_t *p)
{
    assert(skac_access_init(core,99,7,3)==SKAC_OK);
    assert(skac_access_apply(core,p,0)==SKAC_OK);
}
static void denied(skac_access_t *core, skac_verified_event_t *e, skac_decision_t reason)
{
    skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    memset(plan_e,0xa5,sizeof(plan_e));plan.count=0xa5a5;plan.credential_id=0xa5a5a5a5u;
    assert(skac_access_evaluate(core,e,&plan)==reason);
    assert(plan.decision==reason && plan.count==0);
    // A reused output buffer cannot retain a previously authorized action.
    for (size_t i=0; i<SKAC_PLAN_ACTIONS; ++i) assert(plan.actions[i].action.id==0);
}
static void test_event_gates(void)
{
    skac_access_t core;
    skac_access_policy_t p=base_policy();
    setup(&core,&p);
    skac_verified_event_t e=event_at(1);
    for (int assurance=SKAC_INTERNAL_UNVERIFIED; assurance<=SKAC_INTERNAL_LIMITED_NATIVE; ++assurance) {
        e.assurance=(skac_internal_assurance_t)assurance;
        e.data.id.sequence=UINT64_MAX;
        denied(&core,&e,SKAC_DENY_UNVERIFIED);
        assert(core.last_sequence==0);
    }
    e=event_at(1); e.data.credential.keypad=8;
    denied(&core,&e,SKAC_DENY_WRONG_DEVICE);
    e=event_at(1); e.data.credential.pairing_generation=2;
    denied(&core,&e,SKAC_DENY_WRONG_DEVICE);
    e=event_at(1); e.data.id.boot=98;
    denied(&core,&e,SKAC_DENY_STALE_EVENT);
    e=event_at(1); e.data.session_generation=0;
    denied(&core,&e,SKAC_DENY_INVALID);
    e=event_at(1); e.data.credential.method=SKAC_METHOD_NONE;
    denied(&core,&e,SKAC_DENY_INVALID);
    e=event_at(0);
    denied(&core,&e,SKAC_DENY_INVALID);
    e=event_at(1);
    skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW);
    assert(plan.count==2 && plan.credential_id==11 && plan.policy_revision==1 && plan.hardware_generation==5);
    assert(plan.actions[0].action.id==10 && plan.actions[0].rule_id==1);
    assert(plan.actions[1].action.id==20 && plan.actions[1].rule_id==1);
    assert(plan.profile==1 && !plan.default_access);
    denied(&core,&e,SKAC_DENY_STALE_EVENT);
    e=event_at(2); e.data.monotonic_ms=100;
    denied(&core,&e,SKAC_DENY_STALE_EVENT);
    e=event_at(2); e.data.credential.method=SKAC_METHOD_PIN; // same slot != same credential
    denied(&core,&e,SKAC_DENY_UNKNOWN_CREDENTIAL);
    assert(core.last_sequence==2);
    p.credentials[0].enabled=false;
    assert(skac_access_apply(&core,&p,1)==SKAC_OK);
    e=event_at(3);
    denied(&core,&e,SKAC_DENY_DISABLED_CREDENTIAL);
    p.credentials[0].enabled=true;
    assert(skac_access_apply(&core,&p,2)==SKAC_OK);
    denied(&core,&e,SKAC_DENY_STALE_EVENT); // enabling cannot replay the denial
    p.credentials[0].profile=0; // no profile: no_rule
    assert(skac_access_apply(&core,&p,3)==SKAC_OK);
    e=event_at(4);
    denied(&core,&e,SKAC_DENY_NO_RULE);
    assert(core.last_sequence==4);
    assert(skac_access_apply(&core,&p,0)==SKAC_CONFLICT);
    p.credentials[0].key.pairing_generation=2;
    assert(skac_access_apply(&core,&p,4)==SKAC_CONFLICT && core.revision==4);
    assert(skac_access_rebind(&core,7,3,4)==SKAC_CONFLICT);
    assert(skac_access_rebind(&core,7,4,4)==SKAC_OK);
    assert(core.policy.credential_count==0 && core.last_sequence==4);
    e=event_at(5);
    denied(&core,&e,SKAC_DENY_WRONG_DEVICE);
    e.data.credential.pairing_generation=4;
    denied(&core,&e,SKAC_DENY_UNKNOWN_CREDENTIAL);
}
static void test_validation(void)
{
    skac_access_policy_t p=base_policy();
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p.hardware_generation=0;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.credential_count=129;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.credentials[0].label[0]='\n';
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); memset(p.credentials[0].label,'x',sizeof(p.credentials[0].label));
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.credential_count=2; p.credentials[1]=p.credentials[0]; p.credentials[1].id=12;
    assert(skac_access_policy_validate(&p)==SKAC_CONFLICT);
    p.credentials[1].key.method=SKAC_METHOD_PIN; // separate reference/method
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p=base_policy(); p.actions[0].output_index=2;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.actions[0].kind=SKAC_ACTION_SET_ACTIVE; p.actions[0].pulse_ms=0;
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p=base_policy(); p.actions[0].pulse_ms=SKAC_PULSE_MAX_MS+1u;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.actions[0].pulse_ms=0;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.action_count=4;
    p.actions[3]=(skac_action_t){.id=40,.kind=SKAC_ACTION_TOGGLE,.output_index=0};
    p.profiles[0].action_count=3; p.profiles[0].action_ids[2]=40;
    assert(skac_access_policy_validate(&p)==SKAC_OK); // ordered same-output actions are allowed
    p=base_policy(); p.actions[1].mqtt_reference=0;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.actions[1].escape_mode=SKAC_ESCAPE_JSON;
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p.actions[1].escape_mode=2;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.action_count=4;
    p.actions[3]=(skac_action_t){.id=40,.kind=SKAC_ACTION_HTTP,.http_reference=4,.escape_mode=SKAC_ESCAPE_JSON};
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p.actions[3].escape_mode=2;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.profiles[0].action_ids[0]=999;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.credentials[0].profile=2; // unused slot
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.credentials[0].profile=SKAC_PROFILES+1;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.profiles[0].action_count=5;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.profiles[0].action_ids[1]=10;
    assert(skac_access_policy_validate(&p)==SKAC_CONFLICT); // duplicate within a profile
    p=base_policy(); p.profiles[0].action_ids[2]=30;      // id beyond action_count
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.profiles[1].action_count=1;        // data in an unused slot
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.profiles[0].name[0]='\n';
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p=base_policy(); p.profiles[0].action_count=0;        // an empty profile is valid
    p.profiles[0].action_ids[0]=p.profiles[0].action_ids[1]=0;
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    // Default access: known slot, method subset, unique keypad, unused slots zero.
    p=base_policy(); p.defaults[0]=(skac_default_access_t){7,1,SKAC_DEFAULT_METHODS};
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p.defaults[0].methods=SKAC_METHOD_BIT(SKAC_METHOD_NONE);
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p.defaults[0].methods=SKAC_DEFAULT_METHODS; p.defaults[0].profile=2;
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    p.defaults[0].profile=0; // off, filter kept
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    p.defaults[1]=p.defaults[0];
    assert(skac_access_policy_validate(&p)==SKAC_CONFLICT);
    p.defaults[1]=(skac_default_access_t){0,1,0};
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
    skac_access_t core; p=base_policy(); setup(&core,&p);
    skac_access_t before=core; p.credentials[0].profile=9;
    assert(skac_access_apply(&core,&p,1)==SKAC_INVALID);
    assert(memcmp(&before,&core,sizeof(core))==0);
    // Default access of a keypad that is not bound is refused.
    p=base_policy(); p.defaults[0]=(skac_default_access_t){8,1,SKAC_DEFAULT_METHODS};
    assert(skac_access_apply(&core,&p,1)==SKAC_CONFLICT);
}
static void test_lock_and_tie_order(void)
{
    skac_access_policy_t p=base_policy();
    // The Lock button is the keypad's credential with method NONE, reference 0.
    p.credentials[p.credential_count++]=(skac_credential_t){.id=50,.key={7,3,SKAC_METHOD_NONE,0},.enabled=true,.profile=3,.label="Lock button"};
    p.profiles[2]=(skac_profile_t){.name="Close",.action_count=2,.action_ids={30,20},
        .conditions=SKAC_CONDITION_OK|SKAC_CONDITION_KO<<2};
    skac_access_t core; setup(&core,&p);
    skac_verified_event_t e=event_at(1);
    skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW);
    assert(plan.actions[0].rule_id==1 && plan.actions[1].rule_id==1);
    e=event_at(2); e.data.kind=SKAC_EVENT_LOCK; e.data.credential.method=SKAC_METHOD_NONE;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW);
    assert(plan.count==1 && plan.credential_id==50 && plan.actions[0].action.id==30 && plan.actions[0].rule_id==3);
    e=event_at(3); e.data.kind=SKAC_EVENT_LOCK; // malformed credential-bearing Lock
    denied(&core,&e,SKAC_DENY_INVALID);
    e.data.credential.method=SKAC_METHOD_NONE; e.data.credential.device_reference=1;
    denied(&core,&e,SKAC_DENY_INVALID);
    // A disabled Lock runs only its KO/ALWAYS actions, like any credential.
    p.credentials[1].enabled=false;
    assert(skac_access_apply(&core,&p,core.revision)==SKAC_OK);
    e=event_at(4); e.data.kind=SKAC_EVENT_LOCK; e.data.credential.method=SKAC_METHOD_NONE;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DENY_DISABLED_CREDENTIAL);
    assert(plan.count==1 && plan.credential_id==50 && plan.actions[0].action.id==20);
    // Without a Lock credential, a Lock press has no rule.
    p.credential_count=1;
    assert(skac_access_apply(&core,&p,core.revision)==SKAC_OK);
    e=event_at(5); e.data.kind=SKAC_EVENT_LOCK; e.data.credential.method=SKAC_METHOD_NONE;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DENY_NO_RULE && !plan.count);
    // A Lock credential has reference 0; credential events never match it.
    p=base_policy();p.credentials[p.credential_count++]=(skac_credential_t){.id=50,.key={7,3,SKAC_METHOD_NONE,1},.enabled=true,.label="Lock button"};
    assert(skac_access_policy_validate(&p)==SKAC_INVALID);
}
static void test_maximum_plan(void)
{
    // One profile plans an event: SKAC_RULE_ACTIONS entries hold every plan.
    skac_access_policy_t p=base_policy();
    p.action_count=4;
    for (size_t a=0; a<4; ++a)
        p.actions[a]=(skac_action_t){.id=(uint32_t)(a+1),.kind=SKAC_ACTION_MQTT,.mqtt_reference=(uint16_t)(a+1)};
    p.profiles[0]=(skac_profile_t){.name="Full",.action_count=4,.action_ids={4,3,2,1}};
    skac_access_t core; setup(&core,&p);
    skac_verified_event_t e=event_at(1);
    skac_planned_action_t plan_e[SKAC_RULE_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW);
    assert(plan.count==SKAC_RULE_ACTIONS);
    for (size_t i=0; i<SKAC_RULE_ACTIONS; ++i)
        assert(plan.actions[i].rule_id==1 && plan.actions[i].action.id==4-i); // profile order
    printf("Fixed access state=%zu bytes, policy=%zu bytes, maximum plan=%zu bytes\n",
           sizeof(core),sizeof(core.policy),sizeof(plan)+sizeof(plan_e));
}
static void test_full_credential_and_lock_capacity(void)
{
    skac_access_policy_t p={0};
    p.hardware_generation=1;p.action_count=4;
    for (size_t a=0;a<4;++a)
        p.actions[a]=(skac_action_t){.id=(uint32_t)(a+1),.kind=SKAC_ACTION_MQTT,
            .mqtt_reference=(uint16_t)(a+1)};
    // Full personal capacity plus one Lock credential per keypad.
    for (size_t i=0;i<SKAC_MAX_CREDENTIALS;++i) {
        const bool lock=i>=SKAC_CREDENTIAL_CAPACITY;
        p.credentials[i]=(skac_credential_t){.id=(uint32_t)(i+1),
            .key={.keypad=7+(lock?i-SKAC_CREDENTIAL_CAPACITY:i%SKAC_MAX_KEYPADS),.pairing_generation=3,
                .method=lock?SKAC_METHOD_NONE:SKAC_METHOD_PIN,.device_reference=lock?0:(uint32_t)i},.enabled=true};
        snprintf(p.credentials[i].label,sizeof(p.credentials[i].label),"Credential %zu",i+1);
        p.credentials[i].profile=(uint8_t)(i%SKAC_PROFILES+1);
    }
    for (size_t i=0;i<SKAC_PROFILES;++i) {
        p.profiles[i]=(skac_profile_t){.action_count=4,.action_ids={1,2,3,4}};
        snprintf(p.profiles[i].name,sizeof(p.profiles[i].name),"Profile %zu",i+1);
    }
    p.credential_count=SKAC_MAX_CREDENTIALS;
    assert(skac_access_policy_validate(&p)==SKAC_OK);
    // Lock slots are not personal capacity, and vice versa.
    skac_access_policy_t over=p;over.credentials[SKAC_CREDENTIAL_CAPACITY].key.method=SKAC_METHOD_PIN;
    over.credentials[SKAC_CREDENTIAL_CAPACITY].key.device_reference=UINT32_C(9999);
    assert(skac_access_policy_validate(&over)==SKAC_CAPACITY);
    skac_access_t core;
    assert(skac_access_init(&core,99,7,3)==SKAC_OK);
    for (size_t i=1;i<SKAC_MAX_KEYPADS;++i)
        assert(skac_access_bind_keypad(&core,7+i,3,core.revision)==SKAC_OK);
    assert(skac_access_apply(&core,&p,core.revision)==SKAC_OK);
    skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    for (size_t i=0;i<SKAC_MAX_CREDENTIALS;++i) {
        skac_verified_event_t e=event_at(i+1);
        e.data.credential=p.credentials[i].key;
        if (i>=SKAC_CREDENTIAL_CAPACITY) e.data.kind=SKAC_EVENT_LOCK;
        assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW);
        assert(plan.count==4 && plan.credential_id==i+1 && plan.actions[0].rule_id==i%SKAC_PROFILES+1);
    }
}
static void test_multiple_keypads(void)
{
    skac_access_t core;skac_access_policy_t p=base_policy();setup(&core,&p);
    assert(skac_access_bind_keypad(&core,8,1,1)==SKAC_OK);
    p.credential_count=3;p.credentials[1]=p.credentials[0];p.credentials[1].id=12;
    p.credentials[1].key.keypad=8;p.credentials[1].key.pairing_generation=1;
    p.credentials[2]=p.credentials[0];p.credentials[2].id=13;p.credentials[2].key.device_reference=1;
    // Independent keypad and enhanced-finger IDs may explicitly share a profile.
    assert(skac_access_apply(&core,&p,2)==SKAC_OK);
    skac_verified_event_t e=event_at(1);skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW&&plan.credential_id==11);
    e=event_at(2);e.data.credential.keypad=8;e.data.credential.pairing_generation=1;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW&&plan.credential_id==12&&plan.actions[0].action.id==10);
    e=event_at(3);e.data.credential.device_reference=1;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW&&plan.credential_id==13&&plan.actions[0].action.id==10);
    p.credential_count=5;
    p.credentials[3]=(skac_credential_t){.id=14,.key={7,3,SKAC_METHOD_NONE,0},.enabled=true,.profile=2,.label="Lock button"};
    p.credentials[4]=(skac_credential_t){.id=15,.key={8,1,SKAC_METHOD_NONE,0},.enabled=true,.profile=3,.label="Lock button"};
    p.profiles[1]=(skac_profile_t){.name="Lock 7",.action_count=1,.action_ids={10}};
    p.profiles[2]=(skac_profile_t){.name="Lock 8",.action_count=1,.action_ids={30}};
    p.defaults[0]=(skac_default_access_t){7,1,SKAC_DEFAULT_METHODS};
    p.defaults[1]=(skac_default_access_t){8,2,SKAC_DEFAULT_METHODS};
    assert(skac_access_apply(&core,&p,3)==SKAC_OK);
    e=event_at(4);e.data.kind=SKAC_EVENT_LOCK;e.data.credential.method=SKAC_METHOD_NONE;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW&&plan.count==1&&plan.actions[0].action.id==10);
    e=event_at(5);e.data.kind=SKAC_EVENT_LOCK;e.data.credential.method=SKAC_METHOD_NONE;e.data.credential.keypad=8;e.data.credential.pairing_generation=1;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW&&plan.count==1&&plan.actions[0].action.id==30);
    assert(skac_access_bind_keypad(&core,7,4,4)==SKAC_OK);
    assert(core.policy.credential_count==2&&core.policy.credentials[0].id==12&&core.policy.credentials[1].id==15);
    assert(core.last_sequence==5);
    // A new association drops only that keypad's Default access; profiles stay.
    assert(!core.policy.defaults[0].keypad&&core.policy.defaults[1].keypad==8&&core.policy.profiles[0].name[0]);
    e=event_at(6);denied(&core,&e,SKAC_DENY_WRONG_DEVICE);
    e.data.credential.keypad=8;e.data.credential.pairing_generation=1;
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW&&plan.credential_id==12);
    assert(skac_access_bind_keypad(&core,8,1,5)==SKAC_CONFLICT);
    assert(skac_access_bind_keypad(&core,9,1,5)==SKAC_OK);
    assert(skac_access_bind_keypad(&core,10,1,6)==SKAC_OK);
    assert(skac_access_bind_keypad(&core,11,1,7)==SKAC_CAPACITY);
}
static void test_action_disable(void)
{
    skac_access_t core;skac_access_policy_t policy=base_policy();skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e)};
    policy.actions[0].disabled=true;setup(&core,&policy);
    skac_verified_event_t event=event_at(1);
    assert(skac_access_evaluate(&core,&event,&plan)==SKAC_DECISION_ALLOW&&plan.count==1&&plan.actions[0].action.id==20);
    policy.actions[1].disabled=true;
    assert(skac_access_apply(&core,&policy,core.revision)==SKAC_OK);
    // Every action disabled: the credential is still authorized, with nothing to run.
    event=event_at(2);assert(skac_access_evaluate(&core,&event,&plan)==SKAC_DECISION_ALLOW&&plan.count==0);
    policy.actions[0].disabled=false;
    assert(skac_access_apply(&core,&policy,core.revision)==SKAC_OK);
    event=event_at(3);assert(skac_access_evaluate(&core,&event,&plan)==SKAC_DECISION_ALLOW&&plan.count==1&&plan.actions[0].action.id==10);
}
static void test_caller_capacity(void)
{
    // ADR-041: plan entries are caller-sized. A buffer that fits the matched
    // rule works; one that does not rejects the whole plan, never truncates it.
    skac_access_policy_t policy=base_policy();skac_access_t core;setup(&core,&policy);
    skac_planned_action_t fit[2];skac_action_plan_t plan={SKAC_PLAN_BUFFER(fit)};
    skac_verified_event_t e=event_at(1);
    assert(skac_access_evaluate(&core,&e,&plan)==SKAC_DECISION_ALLOW && plan.count==2 &&
           plan.capacity==2 && plan.actions==fit);
    skac_planned_action_t small[1];skac_action_plan_t tight={SKAC_PLAN_BUFFER(small)};
    memset(small,0xa5,sizeof(small));
    e=event_at(2);
    assert(skac_access_evaluate(&core,&e,&tight)==SKAC_DENY_INVALID && tight.count==0 &&
           tight.decision==SKAC_DENY_INVALID && small[0].action.id==0 && tight.actions==small);
    assert(core.last_sequence==2); // consumed: a later retry cannot replay it
    skac_action_plan_t none={0};
    e=event_at(3);
    assert(skac_access_evaluate(&core,&e,&none)==SKAC_DENY_INVALID && none.count==0 && !none.actions);
}
// Phase B: per-assignment conditions, credential schedules and fail-closed clock.
static skac_decision_t run(skac_access_t *core, uint64_t sequence, int64_t wall_ms, bool clock,
                           uint32_t expected[4], size_t *count)
{
    skac_planned_action_t entries[SKAC_RULE_ACTIONS];
    skac_action_plan_t plan = {SKAC_PLAN_BUFFER(entries)};
    skac_verified_event_t e = event_at(sequence);
    e.data.wall_time_available = clock;
    e.data.wall_time_ms = wall_ms;
    const skac_decision_t d = skac_access_evaluate(core, &e, &plan);
    assert(plan.decision == d);
    *count = plan.count;
    for (size_t i = 0; i < plan.count; ++i) expected[i] = plan.actions[i].action.id;
    return d;
}
static void test_phase_b(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    skac_access_policy_t p = base_policy();
    p.profiles[0] = (skac_profile_t){.name = "Office", .action_count = 3, .action_ids = {10, 20, 30},
        .conditions = SKAC_CONDITION_OK | SKAC_CONDITION_KO << 2 | SKAC_CONDITION_ALWAYS << 4};
    skac_schedule_t *s = &p.schedules[0];
    strcpy(s->name, "Office");
    s->window_count = 2;
    s->windows[0] = (skac_window_t){.days = 0x1f, .start = 480, .end = 1080};   // Mon-Fri 08:00-18:00
    s->windows[1] = (skac_window_t){.days = 0x20, .start = 1380, .end = 180};   // Sat 23:00-03:00
    skac_access_t core;
    setup(&core, &p);
    uint32_t ids[4]; size_t n; uint64_t seq = 1;
    // Unscheduled: allowed without a clock; OK and ALWAYS run, KO does not.
    assert(run(&core, seq++, 0, false, ids, &n) == SKAC_DECISION_ALLOW && n == 2 && ids[0] == 10 && ids[1] == 30);
    p.credentials[0].enabled = false;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    assert(run(&core, seq++, 0, false, ids, &n) == SKAC_DENY_DISABLED_CREDENTIAL && n == 2 && ids[0] == 20 && ids[1] == 30);
    p.credentials[0].enabled = true;
    p.profiles[0].schedule = 1; // ADR-045: the schedule belongs to the profile
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    const struct { int64_t utc_ms; skac_decision_t d; } cases[] = {
        {1796634000000, SKAC_DECISION_ALLOW},          // Mon 2026-12-07 10:00 CET
        {1796626740000, SKAC_DENY_OUTSIDE_SCHEDULE},   // Mon 07:59
        {1796662800000, SKAC_DENY_OUTSIDE_SCHEDULE},   // Mon 18:00, end is exclusive
        {1797112800000, SKAC_DECISION_ALLOW},          // Sat 23:00
        {1797123540000, SKAC_DECISION_ALLOW},          // Sun 01:59, overnight from Saturday
        {1797123600000, SKAC_DECISION_ALLOW},          // Sun 02:00, still inside
        {1797127200000, SKAC_DENY_OUTSIDE_SCHEDULE},   // Sun 03:00, end is exclusive
        {1797026400000, SKAC_DENY_OUTSIDE_SCHEDULE},   // Fri 23:00: overnight is Saturday only
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        skac_decision_t d = run(&core, seq++, cases[i].utc_ms, true, ids, &n);
        assert(d == cases[i].d);
        if (d == SKAC_DECISION_ALLOW) assert(n == 2 && ids[0] == 10 && ids[1] == 30);
        else assert(n == 2 && ids[0] == 20 && ids[1] == 30);
    }
    // A disabled credential is denied before its schedule is checked.
    p.credentials[0].enabled = false;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    assert(run(&core, seq++, 1796634000000, true, ids, &n) == SKAC_DENY_DISABLED_CREDENTIAL && n == 2);
    p.credentials[0].enabled = true;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    // Scheduled credential without a valid clock fails closed.
    assert(run(&core, seq++, 1796634000000, false, ids, &n) == SKAC_DENY_NO_CLOCK && n == 2 && ids[0] == 20);
    // DST: Sunday window 03:00-04:00 local.
    s->window_count = 1;
    s->windows[0] = (skac_window_t){.days = 0x40, .start = 180, .end = 240};
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    assert(run(&core, seq++, 1774747800000, true, ids, &n) == SKAC_DECISION_ALLOW);       // 03:30 CEST, spring forward
    s->windows[0] = (skac_window_t){.days = 0x40, .start = 120, .end = 180};
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    assert(run(&core, seq++, 1792888200000, true, ids, &n) == SKAC_DECISION_ALLOW);       // 02:30 CEST
    assert(run(&core, seq++, 1792891800000, true, ids, &n) == SKAC_DECISION_ALLOW);       // 02:30 CET again
    // Only KO assignments: the access is authorized and runs nothing; conditions
    // never turn it into a denial (no_rule means no profile with actions).
    p.profiles[0].schedule = 0;
    p.profiles[0].action_count = 1; p.profiles[0].action_ids[1] = p.profiles[0].action_ids[2] = 0;
    p.profiles[0].action_ids[0] = 20; p.profiles[0].conditions = SKAC_CONDITION_KO;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    assert(run(&core, seq++, 0, false, ids, &n) == SKAC_DECISION_ALLOW && n == 0);
    p.profiles[0].action_count = 0; p.profiles[0].action_ids[0] = 0; p.profiles[0].conditions = 0;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    assert(run(&core, seq++, 0, false, ids, &n) == SKAC_DENY_NO_RULE && n == 0);
    p.profiles[0].action_count = 1; p.profiles[0].action_ids[0] = 20; p.profiles[0].conditions = SKAC_CONDITION_KO;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    // Unknown credentials never act.
    skac_verified_event_t unknown = event_at(seq++);
    unknown.data.credential.device_reference = 9;
    denied(&core, &unknown, SKAC_DENY_UNKNOWN_CREDENTIAL);

    // Validation.
    skac_access_policy_t bad = p;
    bad.profiles[0].conditions = 3;
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    bad = p; bad.profiles[0].conditions = SKAC_CONDITION_KO << 2; // beyond action_count
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    bad = p; bad.profiles[0].schedule = 2;                   // empty slot
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    bad = p; bad.profiles[0].schedule = SKAC_SCHEDULES + 1;
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    bad = p; strcpy(bad.schedules[1].name, "x");                // name on an unused slot
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    const skac_window_t windows[] = {{0, 1, 2}, {0x80, 1, 2}, {1, 5, 5}, {1, 1440, 2}, {1, 2, 1440}};
    for (size_t i = 0; i < sizeof(windows) / sizeof(windows[0]); ++i) {
        bad = p; bad.schedules[0].windows[0] = windows[i];
        assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    }
    bad = p; bad.schedules[0].window_count = SKAC_SCHEDULE_WINDOWS + 1;
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    bad = p; bad.schedules[0].name[0] = 0;
    assert(skac_access_policy_validate(&bad) == SKAC_INVALID);
    // Lock credentials carry conditions like any credential.
    bad = p; bad.credentials[bad.credential_count++] = (skac_credential_t){.id = 50,
        .key = {7, 3, SKAC_METHOD_NONE, 0}, .enabled = true, .profile = 2, .single_use = true,
        .label = "Lock button"};
    bad.profiles[1] = (skac_profile_t){.name = "Lock", .action_count = 1, .action_ids = {10},
        .conditions = SKAC_CONDITION_ALWAYS, .schedule = 1};
    assert(skac_access_policy_validate(&bad) == SKAC_OK);
    unsetenv("TZ");
    tzset();
}
// ADR-045: Default access for credentials without their own entry.
static void test_default_access(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    skac_access_policy_t p = base_policy();
    p.profiles[1] = (skac_profile_t){.name = "Default", .action_count = 2, .action_ids = {30, 20},
        .conditions = SKAC_CONDITION_OK | SKAC_CONDITION_KO << 2};
    // Off: credentials without an entry stay unknown, as before ADR-045.
    p.defaults[0] = (skac_default_access_t){7, 0, SKAC_DEFAULT_METHODS};
    skac_access_t core; setup(&core, &p);
    skac_planned_action_t entries[SKAC_RULE_ACTIONS]; skac_action_plan_t plan = {SKAC_PLAN_BUFFER(entries)};
    uint64_t seq = 1;
    skac_verified_event_t e = event_at(seq++); e.data.credential.device_reference = 14;
    denied(&core, &e, SKAC_DENY_UNKNOWN_CREDENTIAL);
    // On: an unknown fingerprint runs the default profile; nothing is written.
    p.defaults[0].profile = 2;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++); e.data.credential.device_reference = 14;
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DECISION_ALLOW);
    assert(plan.default_access && plan.profile == 2 && plan.credential_id == 0 && plan.count == 1 &&
           plan.actions[0].action.id == 30 && plan.actions[0].rule_id == 2);
    assert(core.policy.credential_count == 1);
    // Own entries always win: enabled, disabled or without a profile.
    e = event_at(seq++);
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DECISION_ALLOW && !plan.default_access &&
           plan.credential_id == 11 && plan.actions[0].action.id == 10);
    p.credentials[0].enabled = false;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++);
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DENY_DISABLED_CREDENTIAL && !plan.default_access && plan.count == 0);
    p.credentials[0].enabled = true; p.credentials[0].profile = 0;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++);
    denied(&core, &e, SKAC_DENY_NO_RULE);
    // A saved credential can follow its keypad's Default access: it keeps its
    // own entry and enabled flag, and changes with the keypad's default.
    p.credentials[0].profile = SKAC_PROFILE_DEFAULT;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++);
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DECISION_ALLOW && !plan.default_access &&
           plan.credential_id == 11 && plan.profile == 2 && plan.count == 1 && plan.actions[0].action.id == 30);
    p.credentials[0].enabled = false;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++);
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DENY_DISABLED_CREDENTIAL && plan.profile == 2 &&
           plan.count == 1 && plan.actions[0].action.id == 20);
    p.credentials[0].enabled = true; p.defaults[0].profile = 0; // Default access off: nothing runs
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++);
    denied(&core, &e, SKAC_DENY_NO_RULE);
    p.defaults[0].profile = 2;
    p.defaults[0].methods = SKAC_METHOD_BIT(SKAC_METHOD_NFC); // the type filter applies too
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++);
    denied(&core, &e, SKAC_DENY_NO_RULE);
    p.defaults[0].methods = SKAC_DEFAULT_METHODS; p.credentials[0].profile = 0;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    // Method filter: a PIN is not selected, so it stays unknown.
    p.defaults[0].methods = SKAC_METHOD_BIT(SKAC_METHOD_FINGERPRINT) | SKAC_METHOD_BIT(SKAC_METHOD_NFC);
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++); e.data.credential.method = SKAC_METHOD_PIN; e.data.credential.device_reference = 3;
    denied(&core, &e, SKAC_DENY_UNKNOWN_CREDENTIAL);
    e = event_at(seq++); e.data.credential.method = SKAC_METHOD_NFC; e.data.credential.device_reference = 3;
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DECISION_ALLOW && plan.default_access);
    // The default's schedule applies; outside it, KO actions run (known denial).
    p.schedules[0] = (skac_schedule_t){.name = "Day", .window_count = 1,
        .windows = {{.days = 0x1f, .start = 480, .end = 1080}}};
    p.profiles[1].schedule = 1;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++); e.data.credential.device_reference = 14;
    e.data.wall_time_available = true; e.data.wall_time_ms = 1796626740000; // Mon 07:59 CET
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DENY_OUTSIDE_SCHEDULE && plan.default_access &&
           plan.count == 1 && plan.actions[0].action.id == 20 && skac_decision_known_denial(plan.decision));
    e = event_at(seq++); e.data.credential.device_reference = 14; // no clock
    assert(skac_access_evaluate(&core, &e, &plan) == SKAC_DENY_NO_CLOCK && plan.count == 1);
    // Another keypad's default does not apply; the Lock button never uses one.
    p.profiles[1].schedule = 0;
    p.defaults[0].methods = SKAC_DEFAULT_METHODS;
    assert(skac_access_apply(&core, &p, core.revision) == SKAC_OK);
    e = event_at(seq++); e.data.kind = SKAC_EVENT_LOCK; e.data.credential.method = SKAC_METHOD_NONE;
    denied(&core, &e, SKAC_DENY_NO_RULE);
    assert(skac_access_bind_keypad(&core, 8, 1, core.revision) == SKAC_OK);
    e = event_at(seq++); e.data.credential.keypad = 8; e.data.credential.pairing_generation = 1;
    denied(&core, &e, SKAC_DENY_UNKNOWN_CREDENTIAL);
    // A new pairing generation drops the keypad's Default access.
    assert(skac_access_bind_keypad(&core, 7, 4, core.revision) == SKAC_OK && !core.policy.defaults[0].keypad);
    e = event_at(seq++); e.data.credential.pairing_generation = 4; e.data.credential.device_reference = 14;
    denied(&core, &e, SKAC_DENY_UNKNOWN_CREDENTIAL);
    unsetenv("TZ");
    tzset();
}
int main(void)
{
    skac_planned_action_t zero_e[SKAC_PLAN_ACTIONS];skac_action_plan_t zero={SKAC_PLAN_BUFFER(zero_e)};
    assert(zero.decision == SKAC_DENY_INVALID);
    skac_access_policy_t policy=base_policy();
    policy.actions[1]=(skac_action_t){.id=20,.kind=SKAC_ACTION_HTTP,.http_reference=2};
    skac_access_t core;
    setup(&core,&policy);
    skac_verified_event_t event=event_at(1);
    assert(skac_access_evaluate(&core,&event,&zero)==SKAC_DECISION_ALLOW);
    assert(zero.count==2 && zero.actions[1].action.kind==SKAC_ACTION_HTTP &&
           zero.actions[1].action.http_reference==2 && zero.event_id.sequence==1);
    test_action_disable();test_multiple_keypads();test_validation(); test_event_gates(); test_lock_and_tie_order(); test_maximum_plan();
    test_full_credential_and_lock_capacity();test_caller_capacity();test_phase_b();test_default_access();
    puts("PASS access: default deny, identity scope, freshness, profiles, Default access, deterministic plans and limits");
    return 0;
}
