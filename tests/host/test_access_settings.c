// SPDX-License-Identifier: GPL-3.0-only
// Synthetic configuration fixtures only; no device captures or secrets.
#include "access_settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static access_settings_t settings, restored;
static skac_result_t edit(const char *body,const char **error_out)
{
    cJSON *json=cJSON_Parse(body);assert(json);
    const char *error="";
    skac_result_t result=access_settings_edit(&settings,json,&error);
    if(error_out)*error_out=error;
    cJSON_Delete(json);return result;
}
static void template(const char *body)
{
    const char *error=NULL;
    const skac_result_t result=edit(body,&error);
    if(result!=SKAC_OK)fprintf(stderr,"template failed (%d): %s\n",result,error);
    assert(result==SKAC_OK);
}
static void roundtrip(void)
{
    cJSON *json=access_settings_export(&settings);assert(json);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(json,"schema"))==3);
    assert(!cJSON_GetObjectItemCaseSensitive(json,"outputs"));
    const cJSON *board=cJSON_GetObjectItemCaseSensitive(json,"board");
    assert(cJSON_IsObject(board));
    assert(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(board,"schema"))==3);
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(board,"outputs"))==settings.hardware.output_count);
    char *wire=cJSON_PrintUnformatted(json);cJSON_Delete(json);assert(wire);
    json=cJSON_Parse(wire);assert(json);
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)==SKAC_OK);
    assert(restored.core.policy.action_count==settings.core.policy.action_count);
    assert(restored.hardware.output_count==settings.hardware.output_count);
    for(size_t i=0;i<settings.core.policy.action_count;i++) {
        assert(restored.core.policy.actions[i].pulse_ms==settings.core.policy.actions[i].pulse_ms);
        assert(restored.core.policy.actions[i].output_index==settings.core.policy.actions[i].output_index);
    }
    cJSON_Delete(json);cJSON_free(wire);
}
static void fixture(void)
{
    access_settings_init(&settings,SKAC_TARGET_ESP32C3);
    template("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Lab board\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[],\"led\":null,\"button\":null,\"outputs\":[{\"name\":\"Gate\",\"gpio\":3,\"active_low\":false},{\"name\":\"Lobby\",\"gpio\":4,\"active_low\":false}]}");
    settings.device_count=2;
    settings.devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=1};
    settings.devices[1]=(access_device_t){.id=UINT64_C(0xc00000000002),.generation=1};
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Gate pulse\",\"kind\":\"pulse\",\"output\":\"Gate\",\"pulse_ms\":725}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Lobby toggle\",\"kind\":\"toggle\",\"output\":\"Lobby\"}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":1,\"name\":\"Gate user\",\"enabled\":true,\"actions\":[1]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:02\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":2,\"name\":\"Lobby user\",\"enabled\":true,\"actions\":[2]}",NULL)==SKAC_OK);
}
static void test_template_authority_and_reordering(void)
{
    fixture();
    assert(settings.core.policy.actions[0].pulse_ms==725 && settings.core.policy.actions[1].pulse_ms==0);
    assert(!settings.hardware.outputs[0].disabled && !settings.hardware.outputs[1].disabled);
    const access_settings_t original=settings;
    assert(edit("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Bad\",\"gpio\":[3,4],\"reserved_gpio\":[],\"outputs\":[{\"name\":\"Same\",\"gpio\":3,\"active_low\":false},{\"name\":\"Same\",\"gpio\":4,\"active_low\":false}]}",NULL)!=SKAC_OK);
    settings=original;
    assert(edit("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Bad\",\"gpio\":[3],\"reserved_gpio\":[],\"outputs\":[{\"name\":\"01234567890123456789012345678901\",\"gpio\":3,\"active_low\":false}]}",NULL)!=SKAC_OK);
    settings=original;
    assert(edit("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Bad\",\"gpio\":[3],\"reserved_gpio\":[],\"outputs\":[{\"name\":\"Gate\",\"gpio\":3,\"active_low\":false,\"mode\":\"pulse\"}]}",NULL)!=SKAC_OK);
    settings=original;
    assert(edit("{\"op\":\"output\",\"index\":0}",NULL)==SKAC_UNSUPPORTED);
    assert(edit("{\"op\":\"delete_output\",\"index\":0}",NULL)==SKAC_UNSUPPORTED);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Bad\",\"kind\":\"pulse\",\"output\":0,\"pulse_ms\":10}",NULL)!=SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Bad\",\"kind\":\"pulse\",\"output\":\"Gate\",\"pulse_ms\":0}",NULL)!=SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Bad\",\"kind\":\"on\",\"output\":\"Gate\",\"pulse_ms\":100}",NULL)!=SKAC_OK);

    // Schema 2 edits board exposure/roles only and keeps configured outputs.
    template("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Legacy edit\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[],\"led\":null,\"button\":null}");
    assert(settings.hardware.output_count==2 && !strcmp(settings.hardware.outputs[0].name,"Gate"));
    const uint32_t prior_generation=settings.hardware.generation;
    template("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Lab board\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[],\"led\":null,\"button\":null,\"outputs\":[{\"name\":\"Lobby door\",\"gpio\":4,\"active_low\":false},{\"name\":\"Gate\",\"gpio\":3,\"active_low\":false}]}");
    assert(settings.hardware.generation==prior_generation+1);
    assert(settings.core.policy.actions[0].output_index==1 && settings.core.policy.actions[1].output_index==0);
    assert(settings.core.policy.credentials[0].enabled && settings.core.policy.credentials[1].enabled);
    assert(settings.core.policy.rules[0].enabled && settings.core.policy.rules[1].enabled);
    roundtrip();

    const access_settings_t before=settings;
    const char *error=NULL;
    assert(edit("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Remove used output\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[],\"outputs\":[{\"name\":\"Lobby door\",\"gpio\":4,\"active_low\":false}]}",&error)==SKAC_CONFLICT);
    assert(strstr(error,"Gate pulse"));
    assert(!memcmp(&before,&settings,sizeof(settings)));
    // Exact-name reservation happens globally before GPIO rename fallback: the
    // remaining candidate cannot satisfy both old outputs at once.
    assert(edit("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Ambiguous remap\",\"gpio\":[3,4],\"reserved_gpio\":[],\"outputs\":[{\"name\":\"Lobby door\",\"gpio\":3,\"active_low\":false}]}",&error)==SKAC_CONFLICT);
    assert(strstr(error,"Gate pulse") && !memcmp(&before,&settings,sizeof(settings)));

    // Changing one output's polarity revokes only the mapping that uses it.
    template("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Changed gate\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[],\"outputs\":[{\"name\":\"Lobby door\",\"gpio\":4,\"active_low\":false},{\"name\":\"Gate\",\"gpio\":3,\"active_low\":true}]}");
    assert(!settings.core.policy.credentials[0].enabled && !settings.core.policy.rules[0].enabled);
    assert(settings.core.policy.credentials[1].enabled && settings.core.policy.rules[1].enabled);
    roundtrip();
}
static void test_restore_wiring_match(void)
{
    fixture();
    const skac_config_t previous=settings.hardware;
    access_settings_t candidate=settings;
    candidate.hardware.outputs[0]=settings.hardware.outputs[1];
    candidate.hardware.outputs[1]=settings.hardware.outputs[0];
    strcpy(candidate.hardware.outputs[0].name,"Lobby renamed");
    candidate.hardware.outputs[1].active_low=true;
    candidate.core.policy.actions[0].output_index=1;
    candidate.core.policy.actions[1].output_index=0;
    access_settings_revalidate_wiring(&candidate,&previous);
    assert(!candidate.core.policy.credentials[0].enabled && !candidate.core.policy.rules[0].enabled);
    assert(candidate.core.policy.credentials[1].enabled && candidate.core.policy.rules[1].enabled);
}
static const char *legacy_json(unsigned schema)
{
    static const char v1[] =
        "{\"schema\":1,\"target\":\"esp32c3\",\"revision\":4,\"hardware_generation\":9,"
        "\"devices\":[],\"outputs\":["
        "{\"index\":0,\"name\":\"Fast\",\"gpio\":3,\"enabled\":true,\"active_low\":false,\"mode\":\"pulse\",\"pulse_ms\":275},"
        "{\"index\":1,\"name\":\"Slow\",\"gpio\":4,\"enabled\":true,\"active_low\":true,\"mode\":\"pulse\",\"pulse_ms\":1875}],"
        "\"actions\":["
        "{\"id\":10,\"name\":\"Fast action\",\"enabled\":true,\"kind\":\"pulse\",\"output\":0,\"topic\":\"\",\"payload\":\"\"},"
        "{\"id\":11,\"name\":\"Slow action\",\"enabled\":true,\"kind\":\"pulse\",\"output\":1,\"topic\":\"\",\"payload\":\"\"}],\"credentials\":[]}";
    static const char v2[] =
        "{\"schema\":2,\"target\":\"esp32c3\",\"revision\":4,\"hardware_generation\":9,"
        "\"board\":{\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Old board\",\"gpio\":[3,4],\"reserved_gpio\":[],\"led\":null,\"button\":null},"
        "\"devices\":[],\"outputs\":["
        "{\"index\":0,\"name\":\"Fast\",\"gpio\":3,\"enabled\":true,\"active_low\":false,\"mode\":\"pulse\",\"pulse_ms\":275},"
        "{\"index\":1,\"name\":\"Slow\",\"gpio\":4,\"enabled\":true,\"active_low\":true,\"mode\":\"pulse\",\"pulse_ms\":1875}],"
        "\"actions\":["
        "{\"id\":10,\"name\":\"Fast action\",\"enabled\":true,\"kind\":\"pulse\",\"output\":0,\"topic\":\"\",\"payload\":\"\"},"
        "{\"id\":11,\"name\":\"Slow action\",\"enabled\":true,\"kind\":\"pulse\",\"output\":1,\"topic\":\"\",\"payload\":\"\"}],\"credentials\":[]}";
    return schema==1?v1:v2;
}
static void test_legacy_json_migration(void)
{
    for(unsigned version=1;version<=2;version++) {
        cJSON *json=cJSON_Parse(legacy_json(version));assert(json);
        cJSON *old_outputs=cJSON_GetObjectItemCaseSensitive(json,"outputs");
        cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetArrayItem(old_outputs,0),"enabled");
        cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetArrayItem(old_outputs,1),"enabled");
        assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)==SKAC_OK);
        assert(restored.hardware.output_count==2 && restored.core.policy.action_count==2);
        assert(!restored.hardware.outputs[0].disabled && !restored.hardware.outputs[1].disabled);
        assert(restored.core.policy.actions[0].pulse_ms==275);
        assert(restored.core.policy.actions[1].pulse_ms==1875);
        assert(restored.hardware.outputs[0].active_low==false && restored.hardware.outputs[1].active_low==true);
        assert(access_settings_validate(&restored)==SKAC_OK);
        cJSON_Delete(json);
    }
    cJSON *bad=cJSON_Parse(legacy_json(2));assert(bad);
    cJSON *output=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(bad,"outputs"),0);
    cJSON_ReplaceItemInObjectCaseSensitive(output,"mode",cJSON_CreateString("mystery"));
    assert(access_settings_restore(bad,SKAC_TARGET_ESP32C3,&restored)==SKAC_CORRUPT);
    cJSON_Delete(bad);
    bad=cJSON_Parse(legacy_json(2));assert(bad);
    output=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(bad,"outputs"),1);
    cJSON_ReplaceItemInObjectCaseSensitive(output,"mode",cJSON_CreateString("state"));
    assert(access_settings_restore(bad,SKAC_TARGET_ESP32C3,&restored)==SKAC_CORRUPT);
    cJSON_Delete(bad);
}
int main(void)
{
    test_template_authority_and_reordering();
    test_restore_wiring_match();
    test_legacy_json_migration();
    puts("PASS schema 3 board output authority, name remap, scoped revoke, dependencies and legacy JSON migration");
    return 0;
}
