// SPDX-License-Identifier: GPL-3.0-only
#include "skac_executor.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define PIN(n) (UINT64_C(1) << (n))
typedef struct {
    unsigned writes, mqtt_calls, fail_at;
    bool levels[SKAC_MAX_OUTPUTS], mqtt_available, fail_all;
    unsigned order[64], order_count;
} fake_t;
static bool write_gpio(void *context, uint8_t output, bool active)
{
    fake_t *f=context;
    assert(output<2 && f->order_count<64);
    f->order[f->order_count++]=100u+output;
    ++f->writes;
    // Simulate an ambiguous driver failure: physical level may have changed.
    f->levels[output]=active;
    return !f->fail_all && f->writes!=f->fail_at;
}
static bool enqueue(void *context, uint16_t reference, skac_event_id_t event, uint64_t revision)
{
    fake_t *f=context;
    assert(reference==4 && event.boot==99 && revision==1 && f->order_count<64);
    f->order[f->order_count++]=200;
    ++f->mqtt_calls;
    return f->mqtt_available;
}
static skac_config_t config(void)
{
    skac_config_t c;
    skac_config_defaults(SKAC_TARGET_ESP32,&c);
    c.generation=5; c.output_count=2;
    c.outputs[0]=(skac_output_t){.gpio=18,.mode=SKAC_OUTPUT_PULSE,.pulse_ms=250};
    c.outputs[1]=(skac_output_t){.gpio=19,.mode=SKAC_OUTPUT_STATE};
    strcpy(c.outputs[0].name,"Pulse"); strcpy(c.outputs[1].name,"State");
    return c;
}
static skac_hardware_policy_t hardware(void)
{
    return (skac_hardware_policy_t){.target=SKAC_TARGET_ESP32,.valid_gpio_mask=PIN(40)-1,
        .output_gpio_mask=PIN(34)-1,.module_declared_mask=PIN(18)|PIN(19),.module_confirmed=true};
}
static skac_action_plan_t plan(uint64_t sequence)
{
    skac_action_plan_t p={.event_id={.boot=99,.sequence=sequence},.policy_revision=1,
        .hardware_generation=5,.decision=SKAC_DECISION_ALLOW,.count=3};
    p.actions[0]=(skac_planned_action_t){.rule_id=1,
        .action={.id=20,.kind=SKAC_ACTION_MQTT,.mqtt_reference=4}};
    p.actions[1]=(skac_planned_action_t){.rule_id=1,
        .action={.id=10,.kind=SKAC_ACTION_PULSE,.output_index=0}};
    p.actions[2]=(skac_planned_action_t){.rule_id=2,
        .action={.id=30,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=1}};
    return p;
}
static void setup(skac_executor_t *x, fake_t *f)
{
    memset(f,0,sizeof(*f));
    assert(skac_executor_init(x,99)==SKAC_OK);
    skac_config_t c=config(); skac_hardware_policy_t h=hardware();
    skac_action_providers_t providers={.context=f,.write_output=write_gpio,.enqueue_mqtt=enqueue};
    assert(skac_executor_configure(x,&c,&h,1,&providers)==SKAC_OK);
    assert(f->writes==2 && !f->levels[0] && !f->levels[1] && !x->armed);
    assert(skac_executor_arm(x)==SKAC_OK);
    f->order_count=0;
}
static void test_pulses_and_offline(void)
{
    skac_executor_t x; fake_t f; setup(&x,&f);
    skac_action_plan_t p=plan(1); skac_execution_report_t report;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_OK);
    assert(f.levels[0] && f.levels[1] && f.mqtt_calls==1);
    assert(f.order[0]==100 && f.order[1]==101 && f.order[2]==200); // local phase first
    assert(report.outcomes[0]==SKAC_ACTION_MQTT_DROPPED && report.outcomes[1]==SKAC_ACTION_APPLIED);
    unsigned writes=f.writes;
    assert(skac_executor_submit(&x,&p,101,&report)==SKAC_CONFLICT);
    assert(f.writes==writes && report.count==0); // no duplicate actuation
    p=plan(2); f.mqtt_available=true;
    assert(skac_executor_submit(&x,&p,200,&report)==SKAC_OK);
    assert(report.outcomes[1]==SKAC_ACTION_PULSE_IGNORED && x.outputs[0].pulse_deadline_ms==350);
    assert(report.outcomes[0]==SKAC_ACTION_MQTT_QUEUED && f.writes==writes);
    assert(skac_executor_tick(&x,349)==SKAC_OK && f.levels[0]);
    assert(skac_executor_tick(&x,350)==SKAC_OK && !f.levels[0] && f.levels[1]);
    assert(skac_executor_tick(&x,349)==SKAC_INVALID);
    p=plan(3);
    assert(skac_executor_submit(&x,&p,351,&report)==SKAC_OK && x.outputs[0].pulse_deadline_ms==601);
    assert(skac_executor_disarm(&x)==SKAC_OK && !f.levels[0] && !f.levels[1]);
    p=plan(4); writes=f.writes;
    assert(skac_executor_submit(&x,&p,400,&report)==SKAC_CONFLICT && f.writes==writes);
    assert(skac_executor_arm(&x)==SKAC_OK);
    p=plan(3);
    assert(skac_executor_submit(&x,&p,400,&report)==SKAC_CONFLICT); // disarm does not reset sequence
}
static void test_admission(void)
{
    skac_executor_t x; fake_t f; setup(&x,&f);
    skac_action_plan_t p=plan(1); skac_execution_report_t report;
    p.actions[2].action.output_index=8; // bad LAST action cannot partially pulse first
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_INVALID && f.writes==2 && f.mqtt_calls==0);
    p=plan(1); p.policy_revision=2;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_CONFLICT);
    p=plan(1); p.hardware_generation=6;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_CONFLICT);
    p=plan(1); p.event_id.boot=98;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_CONFLICT);
    p=plan(1); p.decision=SKAC_DENY_UNVERIFIED;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_INVALID);
    p=plan(1); p.count=129;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_INVALID);
    p=plan(1); p.actions[2].action=p.actions[1].action;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_CONFLICT);
    p=plan(1);
    assert(skac_executor_submit(&x,&p,UINT64_MAX-100,&report)==SKAC_CAPACITY);
    assert(f.writes==2 && f.mqtt_calls==0 && x.last_sequence==0);
    assert(skac_executor_tick(&x,100)==SKAC_OK);
    assert(skac_executor_submit(&x,&p,99,&report)==SKAC_INVALID && f.writes==2);
    skac_config_t c=config(); skac_hardware_policy_t h=hardware();
    skac_action_providers_t providers={.context=&f,.write_output=write_gpio};
    assert(skac_executor_configure(&x,&c,&h,2,&providers)==SKAC_CONFLICT); // armed
    assert(skac_executor_disarm(&x)==SKAC_OK);
    h.module_confirmed=false;
    assert(skac_executor_configure(&x,&c,&h,2,&providers)==SKAC_INVALID && f.writes==2);
    assert(x.policy_revision==1); // bad reconfiguration didn't mutate accepted map
    h=hardware();
    assert(skac_executor_configure(&x,&c,&h,1,&providers)==SKAC_CONFLICT);
    c.outputs[0].pulse_ms=300; // same generation cannot hide hardware changes
    assert(skac_executor_configure(&x,&c,&h,2,&providers)==SKAC_CONFLICT && f.writes==2);
    c.generation=6;
    assert(skac_executor_configure(&x,&c,&h,2,&providers)==SKAC_OK && f.writes==4);
    assert(x.policy_revision==2 && x.config.generation==6);
}
static void test_driver_faults(void)
{
    skac_executor_t x; fake_t f; setup(&x,&f);
    skac_action_plan_t p=plan(1); skac_execution_report_t report;
    f.fail_at=f.writes+1;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_PROVIDER_ERROR);
    assert(report.outcomes[1]==SKAC_ACTION_PROVIDER_FAILED && report.outcomes[2]==SKAC_ACTION_SKIPPED_FAULT);
    assert(report.fault_latched && x.fault && !x.armed);
    assert(!f.levels[0] && !f.levels[1]); // immediate safety shutdown after ambiguous failure
    assert(f.mqtt_calls==1); // notification queue independent of GPIO fault
    assert(skac_executor_arm(&x)==SKAC_CONFLICT);
    assert(skac_executor_clear_fault(&x)==SKAC_OK && skac_executor_arm(&x)==SKAC_OK);
    assert(skac_executor_submit(&x,&p,101,&report)==SKAC_CONFLICT); // no implicit retry
    p=plan(2);
    assert(skac_executor_submit(&x,&p,102,&report)==SKAC_OK);
    f.fail_all=true;
    assert(skac_executor_tick(&x,352)==SKAC_PROVIDER_ERROR && !x.armed && x.outputs[0].uncertain);
    assert(skac_executor_clear_fault(&x)==SKAC_CONFLICT);
    f.fail_all=false;
    assert(skac_executor_tick(&x,353)==SKAC_PROVIDER_ERROR); // fault remains latched after recovery
    assert(!f.levels[0] && !f.levels[1] && !x.outputs[0].uncertain);
    assert(skac_executor_clear_fault(&x)==SKAC_OK);
    assert(skac_executor_arm(&x)==SKAC_OK);
    // GPIO level acceptance is not measured actuator success: this is a fake driver only.
}
static void test_optional_providers(void)
{
    skac_executor_t x; fake_t f; setup(&x,&f);
    x.providers.enqueue_mqtt=NULL; // integration entirely disabled, not just offline
    skac_action_plan_t p=plan(1); skac_execution_report_t report;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_OK);
    assert(f.levels[0] && f.levels[1] && f.mqtt_calls==0);
    assert(report.outcomes[0]==SKAC_ACTION_MQTT_DROPPED);
    assert(skac_executor_disarm(&x)==SKAC_OK);
    skac_config_t c; skac_config_defaults(SKAC_TARGET_ESP32,&c);
    skac_hardware_policy_t h=hardware(); h.module_confirmed=false; h.module_declared_mask=0;
    skac_action_providers_t providers={.context=&f,.enqueue_mqtt=enqueue};
    // No relay/LED/button configuration or GPIO writer required for MQTT-only use.
    assert(skac_executor_configure(&x,&c,&h,2,&providers)==SKAC_CONFLICT); // old generation cannot decrease
    c.generation=6;
    assert(skac_executor_configure(&x,&c,&h,2,&providers)==SKAC_OK);
    assert(skac_executor_arm(&x)==SKAC_OK);
    // Match new revision/generation, no physical action requested.
    p=plan(2); p.policy_revision=2; p.hardware_generation=6; p.count=1;
    x.providers.enqueue_mqtt=NULL;
    unsigned writes=f.writes;
    assert(skac_executor_submit(&x,&p,101,&report)==SKAC_OK && f.writes==writes);
    assert(report.outcomes[0]==SKAC_ACTION_MQTT_DROPPED);
}
static void test_disabled_outputs(void)
{
    skac_executor_t x; fake_t f={0};
    assert(skac_executor_init(&x,99)==SKAC_OK);
    skac_config_t c=config();c.outputs[0].disabled=true;
    skac_hardware_policy_t h=hardware();
    skac_action_providers_t providers={.context=&f,.write_output=write_gpio,.enqueue_mqtt=enqueue};
    assert(skac_executor_configure(&x,&c,&h,1,&providers)==SKAC_OK);
    // The disabled entity is preserved but receives no GPIO initialization call.
    assert(f.writes==1 && !f.levels[0] && !f.levels[1]);
    assert(!x.outputs[0].active && !x.outputs[0].uncertain && x.outputs[1].uncertain==false);
    assert(skac_executor_arm(&x)==SKAC_OK);
    skac_action_plan_t p=plan(1);p.count=2;
    skac_execution_report_t report;
    assert(skac_executor_submit(&x,&p,100,&report)==SKAC_DENIED);
    assert(report.count==0 && f.writes==1 && f.mqtt_calls==0 && !f.levels[0] &&
           !x.fault && x.armed && x.last_sequence==0);
    assert(skac_executor_tick(&x,101)==SKAC_OK && f.writes==1 && !f.levels[0]);
    assert(skac_executor_disarm(&x)==SKAC_OK && f.writes==1 && !f.levels[0]);
}
static void test_failed_initialization(void)
{
    skac_executor_t x; fake_t f={.fail_at=1};
    assert(skac_executor_init(&x,99)==SKAC_OK);
    skac_config_t c=config(); skac_hardware_policy_t h=hardware();
    skac_action_providers_t providers={.context=&f,.write_output=write_gpio};
    assert(skac_executor_configure(&x,&c,&h,1,&providers)==SKAC_PROVIDER_ERROR);
    assert(x.fault && x.outputs[0].uncertain && !x.armed);
    assert(skac_executor_arm(&x)==SKAC_CONFLICT);
    assert(skac_executor_tick(&x,1)==SKAC_PROVIDER_ERROR && !x.outputs[0].uncertain);
    assert(skac_executor_clear_fault(&x)==SKAC_OK && skac_executor_arm(&x)==SKAC_OK);
}
int main(void)
{
    test_pulses_and_offline(); test_admission(); test_driver_faults(); test_failed_initialization(); test_optional_providers(); test_disabled_outputs();
    puts("PASS executor: offline GPIO phase, bounded pulses, admission/replay/version gates, disarm and fault recovery");
    return 0;
}
