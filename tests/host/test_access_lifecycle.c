// SPDX-License-Identifier: GPL-3.0-only
// Synthetic identities and settings only; no device captures or secrets.
#include "access_settings.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static access_settings_t settings, copy;
static skac_result_t edit(const char *body,const char **error_out)
{
    cJSON *json=cJSON_Parse(body);assert(json);
    const char *error="";
    skac_result_t result=access_settings_edit(&settings,json,&error);
    if(error_out)*error_out=error;
    cJSON_Delete(json);return result;
}
// A failed edit leaves a partial candidate that production discards: run
// expected failures on a throwaway clone.
static skac_result_t rejected(const char *body,const char **error_out)
{
    access_settings_t saved;access_settings_clone(&saved,&settings);
    const skac_result_t result=edit(body,error_out);
    access_settings_move(&settings,&saved);
    assert(result!=SKAC_OK);return result;
}
static void fixture(void)
{
    access_settings_init(&settings,SKAC_TARGET_ESP32C3);
    const char *error=NULL;
    assert(edit("{\"op\":\"template\",\"schema\":4,\"target\":\"esp32c3\",\"name\":\"Lifecycle board\",\"gpio\":[3,4,8,9],\"reserved_gpio\":[],\"led\":{\"gpio\":8,\"active_low\":true},\"button\":{\"gpio\":9,\"active_low\":true}}",&error)==SKAC_OK);
    assert(edit("{\"op\":\"output\",\"name\":\"Gate\",\"gpio\":3,\"active_low\":false,\"enabled\":true}",&error)==SKAC_OK);
    settings.device_count=2;
    settings.devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=1};
    settings.devices[1]=(access_device_t){.id=UINT64_C(0xc00000000002),.generation=2};
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Gate open\",\"kind\":\"pulse\",\"output\":\"Gate\",\"pulse_ms\":600}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Notify\",\"kind\":\"mqtt\",\"topic\":\"access/events\",\"payload\":\"recognized\"}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Disabled notice\",\"enabled\":false,\"kind\":\"mqtt\",\"topic\":\"access/disabled\",\"payload\":\"fixture\"}",NULL)==SKAC_OK);
    // ADR-045 profiles: slot 1 opens, slot 2 opens and notifies.
    assert(edit("{\"op\":\"profile\",\"slot\":0,\"name\":\"Open\",\"actions\":[1]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"profile\",\"slot\":0,\"name\":\"Open and notify\",\"actions\":[1,2]}",NULL)==SKAC_OK);
    // Association gives each keypad its Lock button credential.
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0,\"name\":\"Lock button\",\"enabled\":true,\"profile\":0}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:02\",\"generation\":2,\"method\":\"Lock\",\"reference\":0,\"name\":\"Lock button\",\"enabled\":true,\"profile\":0}",NULL)==SKAC_OK);
}
static void credential(const char *keypad,uint32_t generation,uint32_t reference,
                       const char *name,bool enabled,const char *actions)
{
    char body[512];
    // The fixture's profiles: "[]" none, "[1]" slot 1, "[1,2]" slot 2.
    const unsigned profile=!strcmp(actions,"[1,2]")?2u:!strcmp(actions,"[1]")?1u:0u;
    snprintf(body,sizeof(body),"{\"op\":\"credential\",\"keypad\":\"%s\",\"generation\":%u,\"method\":\"Fingerprint\",\"reference\":%u,\"name\":\"%s\",\"enabled\":%s,\"profile\":%u}",
             keypad,generation,reference,name,enabled?"true":"false",profile);
    assert(edit(body,NULL)==SKAC_OK);
}
static size_t credential_index(uint64_t keypad,uint32_t reference)
{
    for(size_t i=0;i<settings.core.policy.credential_count;i++) {
        const skac_credential_key_t *key=&settings.core.policy.credentials[i].key;
        if(key->keypad==keypad && key->device_reference==reference)return i;
    }
    return settings.core.policy.credential_count;
}
static void test_credential_action_and_lock_lifecycle(void)
{
    fixture();
    const uint64_t keypad1=settings.devices[0].id,keypad2=settings.devices[1].id;
    credential("C0:00:00:00:00:01",1,4,"Finger one",true,"[1,2]");
    // The fixture's two Lock buttons come first.
    const uint32_t first_id=settings.core.policy.credentials[2].id;
    credential("C0:00:00:00:00:01",1,4,"Renamed finger",false,"[1]");
    assert(settings.core.policy.credential_count==3 && settings.core.policy.credentials[2].id==first_id);
    assert(!strcmp(settings.core.policy.credentials[2].label,"Renamed finger") && !settings.core.policy.credentials[2].enabled);
    // The credential flag decides OK versus denied; its profile is unchanged.
    assert(settings.core.policy.credentials[2].profile==1);
    credential("C0:00:00:00:00:01",1,4,"Reenabled finger",true,"[1,2]");
    credential("C0:00:00:00:00:02",2,4,"Other keypad finger",true,"[1]");
    assert(settings.core.policy.credential_count==4 && credential_index(keypad1,4)!=credential_index(keypad2,4));

    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0,\"name\":\"Front lock\",\"enabled\":true,\"profile\":1}",NULL)==SKAC_OK);
    // The Lock button is the keypad's method-NONE credential, with the same
    // profile and single-use options as any credential.
    const size_t lock=credential_index(keypad1,0);
    assert(lock<settings.core.policy.credential_count && settings.core.policy.credentials[lock].key.method==SKAC_METHOD_NONE &&
           !strcmp(settings.core.policy.credentials[lock].label,"Front lock"));
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0,\"name\":\"Front lock\",\"enabled\":true,\"single_use\":true,\"profile\":2}",NULL)==SKAC_OK);
    assert(credential_index(keypad1,0)==lock && settings.core.policy.credentials[lock].single_use);
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":1,\"name\":\"Front lock\",\"enabled\":true,\"profile\":0}",NULL)==SKAC_INVALID);
    // Suspension is one keypad flag: credentials, profiles and the other keypad are untouched.
    skac_access_policy_t before_suspend;memcpy(&before_suspend,&settings.core.policy,sizeof(before_suspend));
    assert(edit("{\"op\":\"suspend_keypad\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"suspended\":true}",NULL)==SKAC_OK);
    assert(settings.devices[0].suspended && !settings.devices[1].suspended);
    assert(!memcmp(&before_suspend,&settings.core.policy,sizeof(before_suspend)));
    assert(rejected("{\"op\":\"suspend_keypad\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":2,\"suspended\":false}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"suspend_keypad\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"suspended\":1}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"suspend_keypad\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1}",NULL)==SKAC_INVALID);
    (void)rejected("{\"op\":\"revoke_keypad\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1}",NULL); // removed op
    assert(edit("{\"op\":\"suspend_keypad\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"suspended\":false}",NULL)==SKAC_OK);
    assert(!settings.devices[0].suspended && !memcmp(&before_suspend,&settings.core.policy,sizeof(before_suspend)));

    assert(edit("{\"op\":\"delete_credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Fingerprint\",\"reference\":4}",NULL)==SKAC_OK);
    assert(credential_index(keypad1,4)==settings.core.policy.credential_count);
    // A discovered reference can be learned again after deletion; another keypad's
    // identical numeric reference remains a separate key.
    credential("C0:00:00:00:00:01",1,4,"Rediscovered finger",true,"[1]");
    assert(settings.core.policy.credential_count==4 && credential_index(keypad1,4)!=credential_index(keypad2,4));
    // The Lock button can be disabled or emptied, never deleted.
    const char *lock_error=NULL;
    assert(edit("{\"op\":\"delete_credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0}",&lock_error)==SKAC_INVALID);
    assert(strstr(lock_error,"cannot be deleted"));
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0,\"name\":\"Front lock\",\"enabled\":true,\"profile\":0}",NULL)==SKAC_OK);

    const char *error=NULL;
    assert(edit("{\"op\":\"delete_action\",\"id\":1}",&error)==SKAC_CONFLICT);
    assert(strstr(error,"used by a profile"));
    assert(edit("{\"op\":\"delete_action\",\"id\":2}",&error)==SKAC_CONFLICT);
    assert(strstr(error,"used by a profile"));
    assert(edit("{\"op\":\"profile\",\"slot\":2,\"name\":\"Open and notify\",\"actions\":[1]}",NULL)==SKAC_OK);
    // Once no profile uses it, deleting an MQTT action reindexes later provider references
    // while preserving the later action's disabled state and name.
    assert(edit("{\"op\":\"delete_action\",\"id\":2}",&error)==SKAC_OK);
    assert(settings.core.policy.action_count==2 && settings.core.policy.actions[1].id==3);
    assert(settings.core.policy.actions[1].mqtt_reference==2 && settings.core.policy.actions[1].disabled);
    assert(!strcmp(settings.actions[1].name,"Disabled notice"));
    assert(edit("{\"op\":\"delete_template\"}",&error)==SKAC_CONFLICT);
    assert(strstr(error,"outputs") && settings.board.configured);
    assert(edit("{\"op\":\"delete_output\",\"name\":\"Gate\"}",&error)==SKAC_CONFLICT);
    assert(strstr(error,"Gate open") && settings.hardware.output_count==1);
    assert(edit("{\"op\":\"profile\",\"slot\":1,\"name\":\"Open\",\"actions\":[]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"profile\",\"slot\":2,\"name\":\"Open and notify\",\"actions\":[]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"delete_action\",\"id\":1}",&error)==SKAC_OK);
    assert(edit("{\"op\":\"delete_output\",\"name\":\"Gate\"}",&error)==SKAC_OK);
    assert(settings.core.policy.action_count==1 && settings.core.policy.actions[0].id==3);
    assert(settings.core.policy.actions[0].mqtt_reference==1 && settings.core.policy.actions[0].disabled);
    assert(edit("{\"op\":\"delete_template\"}",&error)==SKAC_OK);
    assert(!settings.board.configured && !settings.board.gpio && !settings.hardware.output_count);
    assert(settings.hardware.led_gpio==SKAC_GPIO_UNUSED && settings.hardware.button_gpio==SKAC_GPIO_UNUSED);
    assert(settings.core.policy.action_count==1 && settings.core.policy.actions[0].kind==SKAC_ACTION_MQTT);
    assert(access_settings_validate(&settings)==SKAC_OK);
}
static void replace_keypad(cJSON *item,const char *from,const char *to)
{
    for(;item;item=item->next){
        if(cJSON_IsString(item) && !strcmp(item->valuestring,from))assert(cJSON_SetValuestring(item,to));
        replace_keypad(item->child,from,to);
    }
}
static void test_restore_pairing_and_redaction_lifecycle(void)
{
    fixture();
    credential("C0:00:00:00:00:01",1,9,"Known finger",true,"[1]");
    credential("C0:00:00:00:00:02",2,9,"Other finger",false,"[]");
    cJSON *snapshot=access_settings_export(&settings);assert(snapshot);
    assert(access_settings_restore(snapshot,SKAC_TARGET_ESP32C3,&copy)==SKAC_OK);
    assert(copy.device_count==settings.device_count && copy.core.policy.credential_count==settings.core.policy.credential_count);

    // Restore must retain the exact live pairing set and leave the current profile
    // untouched when the snapshot drops one keypad and its source-scoped records.
    cJSON *partial=cJSON_Duplicate(snapshot,true);assert(partial);
    cJSON_DeleteItemFromArray(cJSON_GetObjectItemCaseSensitive(partial,"devices"),1);
    cJSON *credentials=cJSON_GetObjectItemCaseSensitive(partial,"credentials");
    for(int i=cJSON_GetArraySize(credentials)-1;i>=0;i--) {
        const cJSON *entry=cJSON_GetArrayItem(credentials,i),*keypad=cJSON_GetObjectItemCaseSensitive(entry,"keypad");
        if(cJSON_IsString(keypad) && !strcmp(keypad->valuestring,"C0:00:00:00:00:02"))
            cJSON_DeleteItemFromArray(credentials,i);
    }
    cJSON *request=cJSON_CreateObject();assert(request && cJSON_AddStringToObject(request,"op","restore") && cJSON_AddItemToObject(request,"snapshot",partial));
    const access_settings_t before=settings;const char *error=NULL;
    assert(access_settings_edit(&settings,request,&error)==SKAC_CONFLICT);
    assert(error && strstr(error,"retain every currently associated keypad"));
    assert(!memcmp(&settings,&before,sizeof(settings)));
    // The manager restores over its own private candidate with the same checks.
    copy=settings;error=NULL;
    assert(access_settings_restore_edit(&copy,request,&error)==SKAC_CONFLICT);
    assert(error && strstr(error,"retain every currently associated keypad"));
    cJSON_Delete(request);
    cJSON *repaired=cJSON_Duplicate(snapshot,true);assert(repaired);
    replace_keypad(repaired,"C0:00:00:00:00:02","C0:00:00:00:00:03");
    request=cJSON_CreateObject();assert(request && cJSON_AddStringToObject(request,"op","restore") && cJSON_AddItemToObject(request,"snapshot",repaired));
    copy=settings;assert(access_settings_restore_edit(&copy,request,&error)==SKAC_CONFLICT && strstr(error,"re-paired keypad"));
    assert(access_settings_edit(&settings,request,&error)==SKAC_CONFLICT && !memcmp(&settings,&before,sizeof(settings)));
    cJSON_DeleteItemFromObject(request,"snapshot");assert(cJSON_AddStringToObject(request,"snapshot","bad"));
    copy=settings;assert(access_settings_restore_edit(&copy,request,&error)==SKAC_INVALID && strstr(error,"incompatible"));
    cJSON_ReplaceItemInObject(request,"op",cJSON_CreateString("reset"));
    copy=settings;assert(access_settings_restore_edit(&copy,request,&error)==SKAC_INVALID);
    cJSON_Delete(request);

    // Restore the complete validated profile through the edit API.
    cJSON *restore=cJSON_CreateObject();assert(restore && cJSON_AddStringToObject(restore,"op","restore") && cJSON_AddItemToObject(restore,"snapshot",snapshot));
    copy=settings;assert(access_settings_restore_edit(&copy,restore,&error)==SKAC_OK);
    assert(copy.revision==before.revision+1 && copy.hardware.generation==before.hardware.generation+1);
    assert(access_settings_edit(&settings,restore,&error)==SKAC_OK);
    assert(!memcmp(&settings,&copy,sizeof(settings)));
    assert(settings.device_count==2 && settings.core.policy.credential_count==4 && settings.hardware.output_count==1);
    assert(!settings.core.policy.credentials[credential_index(settings.devices[1].id,9)].enabled);
    cJSON_Delete(restore);
    assert(access_settings_validate(&settings)==SKAC_OK);
}
static size_t allocation_count,allocation_failure;
static void *fail_allocation(size_t size)
{
    return ++allocation_count==allocation_failure?NULL:malloc(size);
}
static void test_export_allocation_failures_leave_profile_unchanged(void)
{
    fixture();credential("C0:00:00:00:00:01",1,1,"Public UTF-8 é",true,"[1]");
    const access_settings_t before=settings;bool reached_success=false;
    for(size_t failure=1;failure<1000;failure++) {
        allocation_count=0;allocation_failure=failure;
        cJSON_Hooks hooks={.malloc_fn=fail_allocation,.free_fn=free};cJSON_InitHooks(&hooks);
        cJSON *json=access_settings_export(&settings);
        cJSON_InitHooks(NULL);
        if(allocation_count<failure) {assert(json);cJSON_Delete(json);reached_success=true;break;}
        assert(!json && !memcmp(&settings,&before,sizeof(settings)));
    }
    assert(reached_success);
    assert(skac_label_valid("José — NFC",48));
    assert(!skac_label_valid("\xc0\xaf",3) && !skac_label_valid("\xed\xa0\x80",4));
    const access_settings_t before_bad_topic=settings;
    assert(edit("{\"op\":\"action\",\"id\":0,\"name\":\"Bad topic\",\"kind\":\"mqtt\",\"topic\":\"access/#\",\"payload\":\"fixture\"}",NULL)==SKAC_INVALID);
    assert(!memcmp(&settings,&before_bad_topic,sizeof(settings)));
    assert(access_settings_validate(&settings)==SKAC_OK);
}
// Phase B JSON: schedules, conditions and single use survive export/restore,
// and a document can never carry a restriction this firmware would skip.
static skac_result_t restore_text(const char *text)
{
    cJSON *json=cJSON_Parse(text);assert(json);
    const skac_result_t result=access_settings_restore(json,SKAC_TARGET_ESP32C3,&copy);
    cJSON_Delete(json);if(result==SKAC_OK)access_settings_release(&copy);return result;
}
static void test_phase_b_json(void)
{
    fixture();
    const char *error=NULL;
    const char *office="{\"op\":\"schedule\",\"slot\":2,\"name\":\"Office\",\"windows\":[{\"days\":31,\"start\":480,\"end\":1080},{\"days\":32,\"start\":1380,\"end\":180}]}";
    assert(edit(office,&error)==SKAC_OK);
    assert(settings.core.policy.schedules[1].window_count==2 && settings.core.policy.schedules[1].windows[1].end==180);
    assert(rejected("{\"op\":\"schedule\",\"slot\":5,\"name\":\"x\",\"windows\":[{\"days\":1,\"start\":0,\"end\":1}]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"schedule\",\"slot\":1,\"name\":\"x\",\"windows\":[]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"schedule\",\"slot\":1,\"name\":\"x\",\"windows\":[{\"days\":1,\"start\":5,\"end\":5}]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"schedule\",\"slot\":1,\"name\":\"x\",\"windows\":[{\"days\":1,\"start\":0,\"end\":1,\"dates\":[]}]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"schedule\",\"slot\":1,\"name\":\"x\",\"holidays\":[],\"windows\":[{\"days\":1,\"start\":0,\"end\":1}]}",NULL)==SKAC_INVALID);
    const char *guest_profile="{\"op\":\"profile\",\"slot\":3,\"name\":\"Guest\",\"actions\":[1,2],\"conditions\":[\"ok\",\"always\"],\"schedule\":2}";
    assert(edit(guest_profile,&error)==SKAC_OK);
    const char *scheduled="{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"PIN\",\"reference\":7,\"name\":\"Guest\",\"enabled\":true,\"profile\":3,\"single_use\":true}";
    assert(edit(scheduled,&error)==SKAC_OK);
    const skac_credential_t *guest=&settings.core.policy.credentials[credential_index(settings.devices[0].id,7)];
    const skac_profile_t *guest_rule=&settings.core.policy.profiles[2];
    assert(guest->profile==3 && guest->single_use && guest_rule->schedule==2 && guest_rule->conditions==(SKAC_CONDITION_ALWAYS<<2));
    // Referenced schedules cannot be deleted; unknown or misplaced members are refused.
    assert(rejected("{\"op\":\"delete_schedule\",\"slot\":2}",&error)==SKAC_CONFLICT && strstr(error,"used by a profile"));
    assert(rejected("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"PIN\",\"reference\":7,\"name\":\"Guest\",\"enabled\":true,\"profile\":1,\"valid_until\":0}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"PIN\",\"reference\":7,\"name\":\"Guest\",\"enabled\":true,\"actions\":[1]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"PIN\",\"reference\":7,\"name\":\"Guest\",\"enabled\":true,\"schedule\":2}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"profile\",\"slot\":3,\"name\":\"Guest\",\"actions\":[1],\"conditions\":[\"maybe\"]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"profile\",\"slot\":3,\"name\":\"Guest\",\"actions\":[1],\"conditions\":[\"ok\",\"ko\"]}",NULL)==SKAC_INVALID);
    assert(rejected("{\"op\":\"profile\",\"slot\":3,\"name\":\"Guest\",\"actions\":[1],\"schedule\":3}",&error)==SKAC_INVALID && strstr(error,"existing schedule"));
    // The Lock button takes the same profile and single use.
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"Lock\",\"reference\":0,\"name\":\"Lock\",\"enabled\":true,\"profile\":3,\"single_use\":true}",NULL)==SKAC_OK);
    assert(guest->profile==3 && guest->single_use);

    // Round trip through the schema-8 export, with a suspended keypad and a
    // credential disabled by a wiring change: restore must not re-enable either.
    settings.devices[0].suspended=true;
    settings.core.policy.credentials[credential_index(settings.devices[0].id,7)].enabled=false;
    cJSON *json=access_settings_export(&settings);assert(json);
    assert(cJSON_GetObjectItemCaseSensitive(json,"schema")->valueint==8);
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&copy)==SKAC_OK);
    const size_t g=(size_t)(guest-settings.core.policy.credentials);
    assert(copy.devices[0].suspended && !copy.devices[1].suspended && !copy.core.policy.credentials[g].enabled);
    assert(copy.core.policy.credentials[g].profile==3 && copy.core.policy.credentials[g].single_use &&
           !memcmp(&copy.core.policy.profiles,&settings.core.policy.profiles,sizeof(settings.core.policy.profiles)) &&
           !memcmp(&copy.core.policy.schedules,&settings.core.policy.schedules,sizeof(settings.core.policy.schedules)));
    access_settings_release(&copy);
    char *text=cJSON_PrintUnformatted(json);assert(text);
    // An unknown member anywhere, or restrictions under an older schema, are refused.
    char *bad=malloc(strlen(text)+64);assert(bad);
    snprintf(bad,strlen(text)+64,"{\"holidays\":[],%s",text+1);assert(restore_text(bad)==SKAC_CORRUPT);
    strcpy(bad,text);char *mark=strstr(bad,"\"single_use\":true");assert(mark);memcpy(mark,"\"single_usf\"",12);
    assert(restore_text(bad)==SKAC_CORRUPT);
    strcpy(bad,text);mark=strstr(bad,"\"schema\":8");assert(mark);mark[9]='7';assert(restore_text(bad)!=SKAC_OK);
    strcpy(bad,text);mark=strstr(bad,"\"schema\":8");mark[9]='9';assert(restore_text(bad)!=SKAC_OK);
    // A repeated credential entry is refused (it would rewrite the first one).
    {
        cJSON *twice=cJSON_Parse(text);assert(twice);
        cJSON *list=cJSON_GetObjectItemCaseSensitive(twice,"credentials");
        cJSON_AddItemToArray(list,cJSON_Duplicate(cJSON_GetArrayItem(list,(int)g),true));
        assert(access_settings_restore(twice,SKAC_TARGET_ESP32C3,&copy)==SKAC_CORRUPT);
        cJSON_Delete(twice);
    }
    // Every restriction member is required: a missing one never means "none".
    static const struct { const char *list, *key; } required[]={
        {"devices","suspended"},{"devices","default_profile"},{"devices","default_methods"},
        {"credentials","profile"},{"credentials","single_use"},{"credentials","enabled"},
        {"profiles","slot"},{"profiles","schedule"},{"profiles","actions"},{"profiles","conditions"}};
    for(size_t r=0;r<sizeof(required)/sizeof(required[0]);r++){
        cJSON *missing=cJSON_Parse(text);assert(missing);
        cJSON *list=cJSON_GetObjectItemCaseSensitive(missing,required[r].list);
        const int index=!strcmp(required[r].list,"credentials")?(int)g:0;
        assert(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(list,index),required[r].key));
        cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetArrayItem(list,index),required[r].key);
        assert(access_settings_restore(missing,SKAC_TARGET_ESP32C3,&copy)==SKAC_CORRUPT);
        cJSON_Delete(missing);
    }
    assert(restore_text(text)==SKAC_OK);
    free(bad);free(text);cJSON_Delete(json);
    // Deleting an unreferenced schedule clears its slot.
    assert(edit("{\"op\":\"credential\",\"keypad\":\"C0:00:00:00:00:01\",\"generation\":1,\"method\":\"PIN\",\"reference\":7,\"name\":\"Guest\",\"enabled\":true,\"profile\":1}",NULL)==SKAC_OK);
    assert(guest->profile==1 && !guest->single_use);
    assert(rejected("{\"op\":\"delete_schedule\",\"slot\":2}",NULL)==SKAC_CONFLICT); // still used by profile 3
    assert(edit("{\"op\":\"profile\",\"slot\":3,\"name\":\"Guest\",\"actions\":[1,2],\"conditions\":[\"ok\",\"always\"]}",NULL)==SKAC_OK);
    assert(edit("{\"op\":\"delete_schedule\",\"slot\":2}",NULL)==SKAC_OK && !settings.core.policy.schedules[1].window_count);
    access_settings_release(&settings);
}
int main(void)
{
    test_phase_b_json();
    test_credential_action_and_lock_lifecycle();
    test_restore_pairing_and_redaction_lifecycle();
    test_export_allocation_failures_leave_profile_unchanged();
    puts("PASS credential/action lifecycle, pairing-set restore, allocation failures and MQTT/UTF-8 validation");
    return 0;
}
