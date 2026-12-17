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
    assert(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(json,"schema"))==ACCESS_PROFILE_SCHEMA);
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(json,"outputs"))==settings.hardware.output_count);
    const cJSON *board=cJSON_GetObjectItemCaseSensitive(json,"board");
    assert(cJSON_IsObject(board));
    assert(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(board,"schema"))==4);
    assert(!cJSON_GetObjectItemCaseSensitive(board,"outputs"));
    char *wire=cJSON_PrintUnformatted(json);cJSON_Delete(json);assert(wire);
    json=cJSON_Parse(wire);assert(json);
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)==SKAC_OK);
    assert(restored.core.policy.action_count==settings.core.policy.action_count);
    assert(!memcmp(&restored.hardware.outputs,&settings.hardware.outputs,sizeof(settings.hardware.outputs)));
    assert(restored.hardware.output_count==settings.hardware.output_count);
    for(size_t i=0;i<settings.core.policy.action_count;i++) {
        assert(restored.core.policy.actions[i].pulse_ms==settings.core.policy.actions[i].pulse_ms);
        assert(restored.core.policy.actions[i].output_index==settings.core.policy.actions[i].output_index);
    }
    cJSON_Delete(json);cJSON_free(wire);
}
#define BOARD "\"op\":\"template\",\"schema\":4,\"target\":\"esp32c3\",\"name\":\"Lab board\",\"reserved_gpio\":[],\"led\":null,\"button\":null"
static void fixture(void)
{
    access_settings_init(&settings,SKAC_TARGET_ESP32C3);
    template("{" BOARD ",\"gpio\":[3,4,5,10]}");
    assert(edit("{\"op\":\"output\",\"name\":\"Gate\",\"gpio\":3,\"active_low\":false,\"enabled\":true}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"output\",\"name\":\"Lobby\",\"gpio\":4,\"active_low\":false}",NULL)==SKAC_OK);
    settings.device_count=2;
    settings.devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=1};
    settings.devices[1]=(access_device_t){.id=UINT64_C(0xc00000000002),.generation=1};
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Gate pulse\",\"kind\":\"pulse\",\"output\":\"Gate\",\"pulse_ms\":725}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Lobby toggle\",\"kind\":\"toggle\",\"output\":\"Lobby\"}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"profile\",\"slot\":0,\"name\":\"Gate\",\"actions\":[1],\"conditions\":[\"ok\"]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"profile\",\"slot\":0,\"name\":\"Lobby\",\"actions\":[2]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":1,\"name\":\"Gate user\",\"enabled\":true,\"profile\":1}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:02\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":2,\"name\":\"Lobby user\",\"enabled\":true,\"profile\":2}",NULL)==SKAC_OK);
}
static void rejected(const char *body,skac_result_t expected,const char *message)
{
    const access_settings_t before=settings;const char *error=NULL;
    const skac_result_t result=edit(body,&error);
    if(result!=expected || (message && (!error || !strstr(error,message))))
        fprintf(stderr,"%s -> %d (%s)\n",body,result,error?error:"");
    assert(result==expected);
    if(message)assert(error && strstr(error,message));
    assert(!memcmp(&before,&settings,sizeof(settings)));
}
static void test_board_template_excludes_outputs(void)
{
    fixture();
    assert(settings.core.policy.actions[0].pulse_ms==725 && settings.core.policy.actions[1].pulse_ms==0);
    const uint32_t generation=settings.hardware.generation;
    // Templates describe the board only (schema 4); other schemas and outputs are refused.
    rejected("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Lab board\",\"reserved_gpio\":[],\"led\":null,\"button\":null,\"gpio\":[3,4]}",SKAC_INVALID,"schema 4");
    rejected("{" BOARD ",\"gpio\":[3,4],\"outputs\":[]}",SKAC_INVALID,NULL);
    // A template that stops exposing a configured output pin names that output.
    rejected("{" BOARD ",\"gpio\":[4,5,10]}",SKAC_CONFLICT,"\"Gate\"");
    rejected("{\"op\":\"template\",\"schema\":4,\"target\":\"esp32c3\",\"name\":\"Lab board\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[3],\"led\":null,\"button\":null}",SKAC_CONFLICT,"\"Gate\"");
    rejected("{\"op\":\"template\",\"schema\":4,\"target\":\"esp32c3\",\"name\":\"Lab board\",\"gpio\":[3,4,5,10],\"reserved_gpio\":[],\"led\":{\"gpio\":3,\"active_low\":true},\"button\":null}",SKAC_CONFLICT,"conflicts");
    assert(settings.hardware.generation==generation);
    // Board edits keep outputs, live grants and action references untouched.
    template("{\"op\":\"template\",\"schema\":4,\"target\":\"esp32c3\",\"name\":\"Renamed board\",\"gpio\":[3,4,5,8,10],\"reserved_gpio\":[],\"led\":{\"gpio\":8,\"active_low\":true},\"button\":null}");
    rejected("{\"op\":\"template\",\"schema\":3,\"target\":\"esp32c3\",\"name\":\"Renamed board\",\"gpio\":[3,4,5,8,10],\"reserved_gpio\":[],\"led\":{\"gpio\":8,\"active_low\":true},\"button\":null,\"outputs\":[]}",SKAC_INVALID,"schema 4");
    rejected("{\"op\":\"template\",\"schema\":2,\"target\":\"esp32c3\",\"name\":\"Renamed board\",\"gpio\":[3,4,5,8,10],\"reserved_gpio\":[],\"led\":{\"gpio\":8,\"active_low\":true},\"button\":null}",SKAC_INVALID,"schema 4");
    assert(settings.hardware.generation==generation+1 && settings.hardware.output_count==2);
    assert(!strcmp(settings.hardware.outputs[0].name,"Gate") && !strcmp(settings.hardware.outputs[1].name,"Lobby"));
    assert(settings.core.policy.credentials[0].enabled && settings.core.policy.credentials[1].enabled);
    rejected("{\"op\":\"delete_template\"}",SKAC_CONFLICT,"outputs");
    roundtrip();
}
static void test_output_lifecycle(void)
{
    fixture();
    rejected("{\"op\":\"output\",\"name\":\"Lobby\",\"gpio\":5,\"active_low\":false}",SKAC_CONFLICT,"name");
    rejected("{\"op\":\"output\",\"name\":\"Spare\",\"gpio\":6,\"active_low\":false}",SKAC_CONFLICT,"GPIO 6");
    rejected("{\"op\":\"output\",\"name\":\"Spare\",\"gpio\":3,\"active_low\":false}",SKAC_CONFLICT,"\"Gate\"");
    rejected("{\"op\":\"output\",\"name\":\"Spare\",\"gpio\":5,\"active_low\":false,\"mode\":\"pulse\"}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"output\",\"name\":\"Spare\",\"gpio\":5,\"active_low\":false,\"pulse_ms\":100}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"output\",\"name\":\"01234567890123456789012345678901\",\"gpio\":5,\"active_low\":false}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"output\",\"original\":\"Missing\",\"name\":\"Spare\",\"gpio\":5,\"active_low\":false}",SKAC_NOT_FOUND,NULL);
    rejected("{\"op\":\"delete_output\",\"name\":\"Gate\"}",SKAC_CONFLICT,"Gate pulse");
    rejected("{\"op\":\"delete_output\",\"name\":\"Missing\"}",SKAC_NOT_FOUND,NULL);
    rejected("{\"op\":\"action\",\"id\":0,\"name\":\"Bad\",\"kind\":\"pulse\",\"output\":0,\"pulse_ms\":10}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"action\",\"id\":0,\"name\":\"Bad\",\"kind\":\"pulse\",\"output\":\"Gate\",\"pulse_ms\":0}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"action\",\"id\":0,\"name\":\"Bad\",\"kind\":\"on\",\"output\":\"Gate\",\"pulse_ms\":100}",SKAC_INVALID,NULL);

    // Renaming keeps the output slot, so actions and grants continue to use it.
    uint32_t generation=settings.hardware.generation;
    assert(edit("{\"op\":\"output\",\"original\":\"Lobby\",\"name\":\"Lobby door\",\"gpio\":4,\"active_low\":false,\"enabled\":true}",NULL)==SKAC_OK);
    assert(settings.hardware.generation==generation+1 && settings.hardware.output_count==2);
    assert(!strcmp(settings.hardware.outputs[1].name,"Lobby door") && settings.core.policy.actions[1].output_index==1);
    assert(settings.core.policy.credentials[0].enabled && settings.core.policy.credentials[1].enabled);
    // Changing one output's polarity disables only the grant that uses it.
    assert(edit("{\"op\":\"output\",\"original\":\"Gate\",\"name\":\"Gate\",\"gpio\":3,\"active_low\":true,\"enabled\":true}",NULL)==SKAC_OK);
    assert(settings.hardware.outputs[0].active_low);
    assert(!settings.core.policy.credentials[0].enabled && settings.core.policy.credentials[1].enabled);
    // Disabling is stored on the output and keeps its definition.
    assert(edit("{\"op\":\"output\",\"original\":\"Lobby door\",\"name\":\"Lobby door\",\"gpio\":4,\"active_low\":false,\"enabled\":false}",NULL)==SKAC_OK);
    assert(settings.hardware.outputs[1].disabled && settings.hardware.outputs[1].gpio==4);
    roundtrip();

    // Deleting an unused output compacts later action references by slot.
    assert(edit("{\"op\":\"output\",\"name\":\"Spare\",\"gpio\":5,\"active_low\":false}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"output\",\"name\":\"Buzzer\",\"gpio\":10,\"active_low\":false}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Beep\",\"kind\":\"pulse\",\"output\":\"Buzzer\",\"pulse_ms\":50}",NULL)==SKAC_OK);
    assert(settings.core.policy.actions[2].output_index==3);
    generation=settings.hardware.generation;
    assert(edit("{\"op\":\"delete_output\",\"name\":\"Spare\"}",NULL)==SKAC_OK);
    assert(settings.hardware.generation==generation+1 && settings.hardware.output_count==3);
    assert(settings.core.policy.actions[2].output_index==2 && !strcmp(settings.hardware.outputs[2].name,"Buzzer"));
    assert(settings.core.policy.actions[0].output_index==0 && settings.core.policy.actions[1].output_index==1);
    roundtrip();

    // Outputs need a board template; there is no implicit default exposure.
    access_settings_init(&settings,SKAC_TARGET_ESP32C3);
    rejected("{\"op\":\"output\",\"name\":\"Gate\",\"gpio\":3,\"active_low\":false}",SKAC_CONFLICT,"board template");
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
    assert(!candidate.core.policy.credentials[0].enabled && candidate.core.policy.credentials[1].enabled);
}
static void test_profile_schema(void)
{
    // Only the current JSON profile schema restores (ADR-042).
    fixture();
    cJSON *json=access_settings_export(&settings);assert(json);
    assert(cJSON_GetObjectItemCaseSensitive(json,"schema")->valuedouble==ACCESS_PROFILE_SCHEMA);
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)==SKAC_OK);
    access_settings_release(&restored);
    for(int schema=1;schema<=8;schema++)if(schema!=ACCESS_PROFILE_SCHEMA){
        cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(json,"schema"),schema);
        assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)!=SKAC_OK);
    }
    cJSON_Delete(json);
}
static void test_s3_target_roundtrip(void)
{
    access_settings_t source, restored, rejected;
    access_settings_init(&source,SKAC_TARGET_ESP32S3);
    source.board.configured=true;
    strcpy(source.board.name,"S3 profile");
    source.board.gpio=UINT64_C(1)<<40;
    assert(access_settings_validate(&source)==SKAC_OK);
    cJSON *json=access_settings_export(&source);
    assert(json);
    const cJSON *target=cJSON_GetObjectItemCaseSensitive(json,"target");
    assert(cJSON_IsString(target) && !strcmp(target->valuestring,"esp32s3"));
    memset(&restored,0xa5,sizeof(restored));
    assert(access_settings_restore(json,SKAC_TARGET_ESP32S3,&restored)==SKAC_OK);
    assert(restored.hardware.target==SKAC_TARGET_ESP32S3 && restored.board.gpio==(UINT64_C(1)<<40));
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&rejected)==SKAC_UNSUPPORTED);
    assert(!rejected.revision && !rejected.core.policy.action_count);
    access_settings_release(&restored);
    cJSON_Delete(json);
}
static void test_boot_pairing_generation(void)
{
    fixture();
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0,\"name\":\"Old lock\",\"enabled\":true,\"profile\":1}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"default_access\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"profile\":1,\"methods\":[\"PIN\"]}",NULL)==SKAC_OK);
    settings.core.boot_id=42;
    settings.core.keypad_count=(uint8_t)settings.device_count;
    settings.core.revision=settings.revision;
    for(size_t i=0;i<settings.device_count;i++) {
        settings.core.keypads[i].keypad=settings.devices[i].id;
        settings.core.keypads[i].generation=settings.devices[i].generation;
    }
    uint32_t revision=settings.revision;
    const uint64_t id=settings.devices[0].id;
    // A suspended keypad stays suspended through a new pairing generation.
    settings.devices[0].suspended=true;
    assert(access_settings_bind_keypad(&settings,id,6)==SKAC_OK);
    assert(settings.revision==revision+1 && settings.devices[0].generation==6 && settings.devices[0].suspended);
    // Reassociation drops the keypad's credentials (its Lock included) and
    // creates a fresh, unassigned Lock button credential.
    assert(settings.core.policy.credential_count==2);
    assert(settings.core.policy.credentials[0].key.keypad==settings.devices[1].id);
    const skac_credential_t *lock=&settings.core.policy.credentials[1];
    assert(lock->key.keypad==id && lock->key.pairing_generation==6 && lock->key.method==SKAC_METHOD_NONE &&
           lock->enabled && !strcmp(lock->label,"Lock button"));
    // Profiles and actions stay; the keypad's old Default access does not.
    assert(settings.core.policy.profiles[0].name[0] && settings.core.policy.action_count==2);
    for(size_t i=0;i<SKAC_MAX_KEYPADS;i++)assert(settings.core.policy.defaults[i].keypad!=id);
    assert(settings.hardware.output_count==2 && access_settings_validate(&settings)==SKAC_OK);
    restored=settings;
    assert(access_settings_bind_keypad(&settings,id,6)==SKAC_OK);
    assert(access_settings_bind_keypad(&settings,id,2)==SKAC_CONFLICT);
    assert(memcmp(&restored,&settings,sizeof(settings))==0);
}

// ADR-045: profile lifecycle, references and Default access through the API.
static void test_profiles_and_default_access(void)
{
    fixture();
    const char *K1="\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1";
    char body[512];
    // Names are unique; slot 0 takes the first free slot; the limit is enforced.
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"Gate\",\"actions\":[]}",SKAC_CONFLICT,"name");
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"Bad\",\"actions\":[99]}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"Bad\",\"actions\":[1,2],\"conditions\":[\"ok\"]}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"Bad\",\"actions\":[1],\"conditions\":[\"maybe\"]}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"Bad\",\"actions\":[1],\"schedule\":1}",SKAC_INVALID,"schedule");
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"Bad\",\"actions\":[1],\"priority\":1}",SKAC_INVALID,NULL);
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"012345678901234567890123\",\"actions\":[]}",SKAC_INVALID,NULL);
    for(unsigned i=3;i<=SKAC_PROFILES;i++){
        snprintf(body,sizeof(body),"{\"op\":\"profile\",\"slot\":0,\"name\":\"Profile %u\",\"actions\":[]}",i);
        assert(edit(body,NULL)==SKAC_OK && settings.core.policy.profiles[i-1].name[0]);
    }
    rejected("{\"op\":\"profile\",\"slot\":0,\"name\":\"One more\",\"actions\":[]}",SKAC_CAPACITY,"limit");
    // Editing a slot in place keeps every reference to it.
    assert(edit("{\"op\":\"profile\",\"slot\":1,\"name\":\"Gate and lobby\",\"actions\":[1,2],\"conditions\":[\"ok\",\"always\"]}",NULL)==SKAC_OK);
    assert(settings.core.policy.profiles[0].action_count==2 && settings.core.policy.profiles[0].conditions==(SKAC_CONDITION_ALWAYS<<2));
    assert(settings.core.policy.credentials[0].profile==1);
    // Unknown profile references are refused.
    snprintf(body,sizeof(body),"{\"op\":\"credential\",%s,\"method\":\"PIN\",\"reference\":7,\"name\":\"New\",\"enabled\":true,\"profile\":17}",K1);
    rejected(body,SKAC_INVALID,NULL);
    assert(edit("{\"op\":\"delete_profile\",\"slot\":16}",NULL)==SKAC_OK);
    snprintf(body,sizeof(body),"{\"op\":\"credential\",%s,\"method\":\"PIN\",\"reference\":7,\"name\":\"New\",\"enabled\":true,\"profile\":16}",K1);
    rejected(body,SKAC_INVALID,"existing profile");
    // Default access: needs a profile and at least one type; off keeps the filter.
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":2,\"methods\":[]}",K1);
    rejected(body,SKAC_INVALID,"type");
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":2,\"methods\":[\"PIN\",\"PIN\"]}",K1);
    rejected(body,SKAC_INVALID,NULL);
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":2,\"methods\":[\"Lock\"]}",K1);
    rejected(body,SKAC_INVALID,NULL);
    rejected("{\"op\":\"default_access\",\"keypad\":\"C0:00:00:00:00:09\",\"generation\":1,\"profile\":2,\"methods\":[\"PIN\"]}",SKAC_INVALID,NULL);
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":2,\"methods\":[\"Fingerprint\",\"NFC\"]}",K1);
    assert(edit(body,NULL)==SKAC_OK);
    const skac_default_access_t *d=&settings.core.policy.defaults[0];
    assert(d->keypad==settings.devices[0].id && d->profile==2 &&
           d->methods==(SKAC_METHOD_BIT(SKAC_METHOD_FINGERPRINT)|SKAC_METHOD_BIT(SKAC_METHOD_NFC)));
    // A saved credential can follow the keypad's Default access; the Lock button cannot.
    snprintf(body,sizeof(body),"{\"op\":\"credential\",%s,\"method\":\"NFC\",\"reference\":9,\"name\":\"Courier\",\"enabled\":true,\"profile\":\"default\"}",K1);
    assert(edit(body,NULL)==SKAC_OK);
    assert(settings.core.policy.credentials[settings.core.policy.credential_count-1].profile==SKAC_PROFILE_DEFAULT);
    snprintf(body,sizeof(body),"{\"op\":\"credential\",%s,\"method\":\"Lock\",\"reference\":0,\"name\":\"Lock\",\"enabled\":true,\"profile\":\"default\"}",K1);
    rejected(body,SKAC_INVALID,"Lock");
    snprintf(body,sizeof(body),"{\"op\":\"credential\",%s,\"method\":\"NFC\",\"reference\":9,\"name\":\"Courier\",\"enabled\":true,\"profile\":\"other\"}",K1);
    rejected(body,SKAC_INVALID,NULL);
    // Referenced profiles and actions cannot be deleted.
    rejected("{\"op\":\"delete_profile\",\"slot\":2}",SKAC_CONFLICT,"Default access");
    rejected("{\"op\":\"delete_profile\",\"slot\":1}",SKAC_CONFLICT,"credentials");
    rejected("{\"op\":\"delete_action\",\"id\":2}",SKAC_CONFLICT,"profile");
    rejected("{\"op\":\"delete_profile\",\"slot\":16}",SKAC_NOT_FOUND,NULL);
    // The backup keeps profiles, references and Default access.
    roundtrip();
    cJSON *json=access_settings_export(&settings);assert(json);
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)==SKAC_OK);
    assert(!memcmp(restored.core.policy.profiles,settings.core.policy.profiles,sizeof(settings.core.policy.profiles)));
    assert(!memcmp(restored.core.policy.defaults,settings.core.policy.defaults,sizeof(settings.core.policy.defaults)));
    for(size_t i=0;i<settings.core.policy.credential_count;i++)
        assert(restored.core.policy.credentials[i].profile==settings.core.policy.credentials[i].profile);
    access_settings_release(&restored);
    // A backup that repeats a profile slot is corrupt.
    cJSON *profiles=cJSON_GetObjectItemCaseSensitive(json,"profiles");
    cJSON_AddItemToArray(profiles,cJSON_Duplicate(cJSON_GetArrayItem(profiles,0),true));
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&restored)==SKAC_CORRUPT);
    cJSON_Delete(json);
    // Off keeps the filter; changing wiring turns off a default that uses it.
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":0,\"methods\":[\"NFC\"]}",K1);
    assert(edit(body,NULL)==SKAC_OK && !d->profile && d->methods==SKAC_METHOD_BIT(SKAC_METHOD_NFC));
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":2,\"methods\":[\"NFC\"]}",K1);
    assert(edit(body,NULL)==SKAC_OK);
    assert(edit("{\"op\":\"output\",\"original\":\"Lobby\",\"name\":\"Lobby\",\"gpio\":4,\"active_low\":true,\"enabled\":true}",NULL)==SKAC_OK);
    assert(!d->profile && !settings.core.policy.credentials[0].enabled && !settings.core.policy.credentials[1].enabled);
    // Forgetting a keypad removes its Default access.
    snprintf(body,sizeof(body),"{\"op\":\"default_access\",%s,\"profile\":2,\"methods\":[\"NFC\"]}",K1);
    assert(edit(body,NULL)==SKAC_OK);
    assert(access_settings_forget(&settings,settings.devices[0].id)==SKAC_OK);
    for(size_t i=0;i<SKAC_MAX_KEYPADS;i++)assert(!settings.core.policy.defaults[i].keypad || settings.core.policy.defaults[i].keypad==settings.devices[0].id);
    for(size_t i=0;i<SKAC_MAX_KEYPADS;i++)assert(settings.core.policy.defaults[i].keypad!=UINT64_C(0xc00000000001));
}
int main(void)
{
    test_boot_pairing_generation();
    test_board_template_excludes_outputs();
    test_output_lifecycle();
    test_restore_wiring_match();
    test_profile_schema();
    test_s3_target_roundtrip();
    test_profiles_and_default_access();
    puts("PASS board/output domains, output lifecycle, suspension across reassociation, dependencies and profiles and Default access");
    return 0;
}
