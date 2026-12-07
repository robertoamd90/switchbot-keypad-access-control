#!/usr/bin/env python3
"""Extract production GPIO lifecycle functions and run them with synthetic GPIO pins."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PRODUCTION = ROOT / "components/access_manager/access_manager.c"
BUILD = ROOT / "build/host"


def extract_function(source: str, signature: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"production function signature missing: {signature}")
    opening = source.find("{", start)
    if opening < 0:
        raise AssertionError(f"body missing for {signature}")
    depth = 0
    quote = None
    escaped = line_comment = block_comment = False
    index = opening
    while index < len(source):
        ch = source[index]
        next_ch = source[index + 1] if index + 1 < len(source) else ""
        if line_comment:
            if ch == "\n":
                line_comment = False
        elif block_comment:
            if ch == "*" and next_ch == "/":
                block_comment = False
                index += 1
        elif quote:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == quote:
                quote = None
        elif ch == "/" and next_ch == "/":
            line_comment = True
            index += 1
        elif ch == "/" and next_ch == "*":
            block_comment = True
            index += 1
        elif ch in ('"', "'"):
            quote = ch
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return source[start : index + 1]
        index += 1
    raise AssertionError(f"unterminated production function: {signature}")


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "access_settings.h"
#include "skac_access.h"
#include "skac_executor.h"
#include "skac_hardware.h"
#include "peripheral_manager.h"
#include "driver/gpio.h"

#define ESP_OK 0
#define ESP_FAIL -1
typedef int esp_err_t;
typedef struct {
    access_settings_t settings;
    skac_executor_t executor;
    peripheral_manager_t peripherals;
    bool peripheral_fault;
    uint64_t owned_pins, boot;
    uint32_t ingress_revision;
} app_state_t;
static app_state_t app;
static const skac_action_providers_t providers;
typedef struct { char op; int pin; unsigned level; } gpio_event_t;
static gpio_event_t gpio_events[128];
static size_t gpio_event_count;
static int fail_level_pin=-1, fail_direction_pin=-1, fail_reset_pin=-1;
static void record(char op,int pin,unsigned level){assert(gpio_event_count<128);gpio_events[gpio_event_count++]=(gpio_event_t){op,pin,level};}
esp_err_t gpio_set_level(gpio_num_t pin,uint32_t level){record('L',pin,level);return pin==fail_level_pin?ESP_FAIL:ESP_OK;}
esp_err_t gpio_set_direction(gpio_num_t pin,gpio_mode_t mode){assert(mode==GPIO_MODE_OUTPUT||mode==GPIO_MODE_INPUT);record('D',pin,0);return pin==fail_direction_pin?ESP_FAIL:ESP_OK;}
esp_err_t gpio_reset_pin(gpio_num_t pin){record('R',pin,0);return pin==fail_reset_pin?ESP_FAIL:ESP_OK;}
int gpio_get_level(gpio_num_t pin){(void)pin;return 0;}
int gpio_set_pull_mode(gpio_num_t pin,gpio_pull_mode_t mode){(void)pin;(void)mode;return ESP_OK;}
static uint64_t now_ms(void){return 100;}
static uint64_t bit(unsigned pin){return UINT64_C(1)<<pin;}
static void clear_log(void){gpio_event_count=0;}
static size_t event_at(char op,int pin,size_t start){for(size_t i=start;i<gpio_event_count;i++)if(gpio_events[i].op==op&&gpio_events[i].pin==pin)return i;return SIZE_MAX;}
skac_hardware_policy_t skac_hardware_native_policy(uint64_t module_declared_mask,uint64_t extra_reserved_mask,bool module_confirmed){
    return (skac_hardware_policy_t){.target=SKAC_TARGET_ESP32C3,.valid_gpio_mask=UINT64_MAX,
        .output_gpio_mask=UINT64_MAX,.module_declared_mask=module_declared_mask,
        .extra_reserved_mask=extra_reserved_mask,.module_confirmed=module_confirmed};
}
skac_result_t skac_hardware_validate(const skac_config_t *config,const skac_hardware_policy_t *policy,skac_pin_error_t *error){
    if(error)*error=(skac_pin_error_t){.reason=SKAC_PIN_OK,.gpio=-1};
    if(!policy||policy->target!=config->target)return SKAC_INVALID;
    return skac_config_validate(config);
}
static void reset_fixture(void){memset(&app,0,sizeof(app));clear_log();fail_level_pin=fail_direction_pin=fail_reset_pin=-1;app.boot=99;peripheral_manager_init(&app.peripherals);assert(skac_executor_init(&app.executor,app.boot)==SKAC_OK);}
static access_settings_t fixture(uint32_t revision,uint64_t generation,const int *pins,const bool *active_low,const bool *disabled,size_t count){
    access_settings_t s;access_settings_init(&s,SKAC_TARGET_ESP32C3);s.revision=revision;s.board.configured=true;
    strcpy(s.board.name,"Synthetic board");s.board.gpio=bit(3)|bit(10);s.hardware.generation=generation;s.hardware.output_count=(uint8_t)count;
    s.core.policy.hardware_generation=generation;s.core.policy.output_count=(uint8_t)count;
    for(size_t i=0;i<count;i++){
        s.hardware.outputs[i]=(skac_output_t){.gpio=(int8_t)pins[i],.active_low=active_low[i],.disabled=disabled[i]};
        snprintf(s.hardware.outputs[i].name,sizeof(s.hardware.outputs[i].name),"Relay%d",pins[i]);
    }
    assert(access_settings_validate(&s)==SKAC_OK);return s;
}
static void activate_output(uint8_t index,uint64_t sequence,uint32_t revision,uint64_t generation){
    skac_planned_action_t plan_e[SKAC_PLAN_ACTIONS];skac_action_plan_t plan={SKAC_PLAN_BUFFER(plan_e),.event_id={.boot=app.boot,.sequence=sequence},.policy_revision=revision,
        .hardware_generation=generation,.decision=SKAC_DECISION_ALLOW,.count=1};
    plan.actions[0]=(skac_planned_action_t){.rule_id=1,.action={.id=1,.kind=SKAC_ACTION_SET_ACTIVE,.output_index=index}};
    skac_action_outcome_t report_o[SKAC_PLAN_ACTIONS];skac_execution_report_t report={SKAC_REPORT_BUFFER(report_o)};assert(skac_executor_submit(&app.executor,&plan,sequence*10,&report)==SKAC_OK);
}
'''

TESTS = r'''
static void test_safe_initial_latch(void){
    reset_fixture();const int pins[]={3,10};const bool polarity[]={false,true},disabled[]={false,false};
    access_settings_t candidate=fixture(1,1,pins,polarity,disabled,2);
    assert(apply_settings(&candidate)==SKAC_OK&&app.executor.armed);
    const size_t l3=event_at('L',3,0),d3=event_at('D',3,0),l10=event_at('L',10,0),d10=event_at('D',10,0);
    assert(l3<d3&&l10<d10&&gpio_events[l3].level==0&&gpio_events[l10].level==1);
    assert(app.owned_pins==(bit(3)|bit(10)));
}
static void test_delete_reassign_disable_release(void){
    reset_fixture();const int initial_pins[]={3,10};const bool normal[]={false,false},disabled[]={false,false};
    access_settings_t initial=fixture(1,1,initial_pins,normal,disabled,2);assert(apply_settings(&initial)==SKAC_OK);
    activate_output(0,1,1,1);assert(app.executor.outputs[0].active);
    clear_log();const int deleted_pin[]={10};const bool one_polarity[]={false},one_disabled[]={false};
    access_settings_t remove3=fixture(2,2,deleted_pin,one_polarity,one_disabled,1);
    assert(apply_settings(&remove3)==SKAC_OK);
    const size_t off3=event_at('L',3,0),reset3=event_at('R',3,0);
    assert(off3<reset3&&gpio_events[off3].level==0&&event_at('R',10,0)==SIZE_MAX);
    assert(app.owned_pins==bit(10)&&!app.executor.outputs[0].active);

    activate_output(0,2,2,2);assert(app.executor.outputs[0].active);
    clear_log();const int moved_pin[]={3};
    access_settings_t reassign=fixture(3,3,moved_pin,one_polarity,one_disabled,1);
    assert(apply_settings(&reassign)==SKAC_OK);
    const size_t off10=event_at('L',10,0),reset10=event_at('R',10,0),new_level=event_at('L',3,0),new_dir=event_at('D',3,0);
    assert(off10<reset10&&gpio_events[off10].level==0&&event_at('R',3,0)==SIZE_MAX);
    assert(off10<new_level&&new_level<new_dir&&new_dir<reset10&&gpio_events[new_level].level==0);
    assert(app.owned_pins==bit(3)&&!app.executor.outputs[0].active);

    activate_output(0,3,3,3);assert(app.executor.outputs[0].active);
    clear_log();const bool disabled_pin[]={true};
    access_settings_t disable=fixture(4,4,moved_pin,one_polarity,disabled_pin,1);
    assert(apply_settings(&disable)==SKAC_OK);
    const size_t disable_level=event_at('L',3,0),disable_reset=event_at('R',3,0);
    assert(disable_level<disable_reset&&gpio_events[disable_level].level==0);
    assert(app.owned_pins==0&&!app.executor.outputs[0].active&&!app.executor.outputs[0].uncertain);
    assert(event_at('L',3,disable_reset+1)==SIZE_MAX&&event_at('D',3,disable_reset+1)==SIZE_MAX);
}
static void test_unrelated_changes_and_pulses_preserve_state(void){
    reset_fixture();const int pins[]={3,10};const bool polarity[]={true,false},disabled[]={false,false};
    access_settings_t initial=fixture(1,1,pins,polarity,disabled,2);assert(apply_settings(&initial)==SKAC_OK);
    activate_output(0,1,1,1);clear_log();
    access_settings_t names_only=initial;names_only.revision=2;
    assert(apply_settings(&names_only)==SKAC_OK && app.executor.outputs[0].active && !gpio_event_count);
    skac_planned_action_t pulse_e[SKAC_PLAN_ACTIONS];skac_action_plan_t pulse={SKAC_PLAN_BUFFER(pulse_e),.event_id={99,2},.policy_revision=2,.hardware_generation=1,.decision=SKAC_DECISION_ALLOW,.count=1};
    pulse.actions[0]=(skac_planned_action_t){.rule_id=1,.action={.id=2,.kind=SKAC_ACTION_PULSE,.output_index=1,.pulse_ms=750}};
    skac_action_outcome_t report_o[SKAC_PLAN_ACTIONS];skac_execution_report_t report={SKAC_REPORT_BUFFER(report_o)};assert(skac_executor_submit(&app.executor,&pulse,20,&report)==SKAC_OK);
    clear_log();names_only.revision=3;names_only.hardware.generation=2;names_only.core.policy.hardware_generation=2;
    names_only.hardware.led_gpio=1;names_only.board.gpio|=bit(1);
    assert(apply_settings(&names_only)==SKAC_OK);
    assert(app.executor.outputs[0].active && app.executor.outputs[1].active && app.executor.outputs[1].pulse_deadline_ms==770);
    assert(event_at('L',3,0)==SIZE_MAX && event_at('L',10,0)==SIZE_MAX);
    assert(skac_executor_tick(&app.executor,770)==SKAC_OK && app.executor.outputs[0].active && !app.executor.outputs[1].active);
}
static void test_gpio_errors_fail_closed(void){
    const int pins[]={3};const bool polarity[]={false},disabled[]={false};
    reset_fixture();fail_level_pin=3;access_settings_t level_failure=fixture(1,1,pins,polarity,disabled,1);
    assert(apply_settings(&level_failure)==SKAC_PROVIDER_ERROR);
    assert(!app.executor.armed&&app.executor.fault&&app.executor.outputs[0].uncertain&&
           app.owned_pins==0&&event_at('D',3,0)==SIZE_MAX);

    reset_fixture();fail_direction_pin=3;access_settings_t direction_failure=fixture(1,1,pins,polarity,disabled,1);
    assert(apply_settings(&direction_failure)==SKAC_PROVIDER_ERROR);
    const size_t latch=event_at('L',3,0),direction=event_at('D',3,0);
    assert(latch<direction&&gpio_events[latch].level==0&&!app.executor.armed&&app.executor.fault&&
           app.executor.outputs[0].uncertain&&app.owned_pins==0);

    reset_fixture();access_settings_t initial=fixture(1,1,pins,polarity,disabled,1);
    assert(apply_settings(&initial)==SKAC_OK);activate_output(0,1,1,1);clear_log();
    const access_settings_t saved=app.settings;fail_reset_pin=3;
    access_settings_t removal=fixture(2,2,pins,polarity,disabled,0);
    assert(apply_settings(&removal)==SKAC_PROVIDER_ERROR);
    assert(!app.executor.armed&&app.executor.fault&&app.owned_pins==bit(3));
    assert(!memcmp(&app.settings,&saved,sizeof(saved)));
    assert(event_at('L',3,0)<event_at('R',3,0)&&gpio_events[event_at('L',3,0)].level==0);
    assert(skac_executor_arm(&app.executor)==SKAC_CONFLICT);
    const size_t attempts=gpio_event_count;
    assert(apply_settings(&saved)==SKAC_PROVIDER_ERROR&&gpio_event_count==attempts);
    assert(!memcmp(&app.settings,&saved,sizeof(saved)));
}
int main(void){test_safe_initial_latch();test_delete_reassign_disable_release();test_unrelated_changes_and_pulses_preserve_state();test_gpio_errors_fail_closed();puts("PASS extracted production GPIO lifecycle on synthetic GPIO 3/10; no physical GPIO use");return 0;}
'''


def main() -> None:
    source = PRODUCTION.read_text()
    signatures = [
        "static skac_hardware_policy_t hardware_policy(const access_settings_t *settings)",
        "static bool board_capable(const access_settings_t *settings)",
        "static bool write_output(void *context, uint8_t index, bool active)",
        "static skac_result_t apply_settings(const access_settings_t *candidate)",
    ]
    functions = [extract_function(source, signature) for signature in signatures]
    writer = functions[2]
    if writer.index("gpio_set_level") > writer.index("gpio_set_direction"):
        raise AssertionError("inactive level must be latched before output direction is enabled")
    if "if (output->disabled)" not in writer:
        raise AssertionError("production writer must skip disabled GPIO entities")
    if functions[3].index("skac_executor_reconfigure") > functions[3].index("gpio_reset_pin"):
        raise AssertionError("affected outputs must be reconciled before releasing old pins")

    cache = (BUILD / "CMakeCache.txt").read_text()
    match = re.search(r"^SKAC_JSON_SOURCE:[^=]*=(.+)$", cache, re.MULTILINE)
    if not match:
        raise AssertionError("host build cache lacks the pinned cJSON source path")
    json_include = Path(match.group(1)) / "cJSON"
    program = PRELUDE + "\n" + "\n".join(functions) + r'''
static const skac_action_providers_t providers={.write_output=write_output};
''' + TESTS
    with tempfile.TemporaryDirectory(prefix="skac-gpio-lifecycle-") as tmp:
        c_path = Path(tmp) / "test_gpio_lifecycle.c"
        binary = Path(tmp) / "test_gpio_lifecycle"
        c_path.write_text(program)
        includes = [
            ROOT / "components/access_manager/include",
            ROOT / "components/peripheral_manager/include",
            ROOT / "tests/host/peripheral_shim",
            ROOT / "components/skac_config/include",
            ROOT / "components/skac_access/include",
            ROOT / "components/skac_access/private_include",
            ROOT / "components/skac_hardware/include",
            ROOT / "components/skac_executor/include",
            json_include,
        ]
        command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined"]
        for include in includes:
            command += ["-I", str(include)]
        command += [
            str(c_path),
            str(BUILD / "libaccess_settings.a"),
            str(BUILD / "libskac_executor.a"),
            str(BUILD / "libperipheral_manager.a"),
            str(BUILD / "libskac_access.a"),
            str(BUILD / "libskac_config.a"),
            str(BUILD / "libskac_json.a"),
            "-lm", "-o", str(binary),
        ]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
