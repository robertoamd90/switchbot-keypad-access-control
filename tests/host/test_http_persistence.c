// SPDX-License-Identifier: GPL-3.0-only
#include "access_persist.h"
#include <cJSON.h>
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "maximum_profile.h"

#ifdef ACCESS_SETTINGS_ALLOCATOR_TEST
static size_t alloc_calls,alloc_fail_at,alloc_live;
void *access_test_malloc(size_t size)
{
    ++alloc_calls;
    if(alloc_fail_at && alloc_calls==alloc_fail_at)return NULL;
    void *value=malloc(size);if(value)++alloc_live;return value;
}
void access_test_free(void *value)
{
    if(value){assert(alloc_live);--alloc_live;free(value);}
}
#endif

_Static_assert(sizeof(access_action_info_t)>=ACCESS_LABEL_SIZE+ACCESS_TOPIC_SIZE+ACCESS_PAYLOAD_SIZE,
               "action metadata retains the MQTT compatibility view");

typedef struct { uint8_t bytes[ACCESS_PERSIST_MAX]; size_t size,position; } buffer_t;
static bool contains(const uint8_t *data,size_t size,const char *value)
{
    const size_t length=strlen(value);
    for(size_t i=0;i+length<=size;i++)if(!memcmp(data+i,value,length))return true;
    return false;
}
static const uint8_t *find_bytes(const uint8_t *data,size_t size,const char *value)
{
    const size_t length=strlen(value);
    for(size_t i=0;i+length<=size;i++)if(!memcmp(data+i,value,length))return data+i;
    return NULL;
}
static bool write_bytes(void *context,const uint8_t *data,size_t size)
{
    buffer_t *buffer=context;
    if(size>sizeof(buffer->bytes)-buffer->size)return false;
    memcpy(buffer->bytes+buffer->size,data,size);buffer->size+=size;return true;
}
static size_t borrowed_bytes;
static bool write_borrowed(void *context,const uint8_t *data,size_t size)
{
    borrowed_bytes+=size;
    return write_bytes(context,data,size);
}
static bool read_bytes(void *context,uint8_t *data,size_t size)
{
    buffer_t *buffer=context;
    if(size>buffer->size-buffer->position)return false;
    memcpy(data,buffer->bytes+buffer->position,size);buffer->position+=size;return true;
}
static uint32_t crc32_profile(const uint8_t *data,size_t size)
{
    uint32_t crc=UINT32_MAX;
    for(size_t i=0;i<size;i++){
        crc^=data[i];
        for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^(UINT32_C(0xedb88320)&(0u-(crc&1u)));
    }
    return ~crc;
}
static void profile_crc(buffer_t *profile)
{
    const uint32_t crc=crc32_profile(profile->bytes,profile->size-4);
    for(unsigned i=0;i<4;i++)profile->bytes[profile->size-4+i]=(uint8_t)(crc>>(i*8));
}
static skac_result_t edit_http(access_settings_t *settings,const char *url,
                               const char *headers,const char *body,const char **error)
{
    cJSON *edit=cJSON_CreateObject();assert(edit);
    cJSON_AddStringToObject(edit,"op","action");cJSON_AddNumberToObject(edit,"id",1);
    cJSON_AddStringToObject(edit,"name","lifecycle");cJSON_AddBoolToObject(edit,"enabled",false);
    cJSON_AddStringToObject(edit,"kind","http");cJSON_AddStringToObject(edit,"method","POST");
    cJSON_AddStringToObject(edit,"url",url);cJSON_AddStringToObject(edit,"headers",headers);
    cJSON_AddStringToObject(edit,"body",body);
    const skac_result_t result=access_settings_edit(settings,edit,error);cJSON_Delete(edit);return result;
}
static skac_result_t edit_http_json(access_settings_t *settings,const char *json,const char **error)
{
    cJSON *edit=cJSON_Parse(json);assert(edit);
    const skac_result_t result=access_settings_edit(settings,edit,error);
    cJSON_Delete(edit);return result;
}
static void fill_http_request(access_settings_t *settings,size_t index,size_t content_bytes)
{
    assert(content_bytes>=8u && content_bytes<=ACCESS_HTTP_CONTENT_MAX);
    char url[ACCESS_HTTP_URL_MAX+1u];
    char body[ACCESS_HTTP_BODY_MAX+1u];
    const size_t url_size=content_bytes<ACCESS_HTTP_URL_MAX?content_bytes:ACCESS_HTTP_URL_MAX;
    assert(url_size>=8u);
    memcpy(url,"http://h",8u);
    memset(url+8u,'u',url_size-8u);
    url[url_size]=0;
    const size_t body_size=content_bytes-url_size;
    assert(body_size<=ACCESS_HTTP_BODY_MAX);
    memset(body,'b',body_size);body[body_size]=0;
    settings->core.policy.actions[index]=(skac_action_t){
        .id=(uint32_t)(index+1u),.kind=SKAC_ACTION_HTTP,
        .http_reference=(uint16_t)(index+1u),.disabled=true};
    (void)snprintf(settings->actions[index].name,sizeof(settings->actions[index].name),
                   "http%zu",index+1u);
    assert(access_http_pack(&settings->actions[index],ACCESS_HTTP_POST,3000,url,"",body));
}
static void make_budget_fixture(access_settings_t *settings,size_t first,size_t second,size_t third)
{
    access_settings_init(settings,SKAC_TARGET_ESP32);
    settings->core.policy.action_count=3;
    fill_http_request(settings,0,first);
    fill_http_request(settings,1,second);
    fill_http_request(settings,2,third);
}
static void make_single_http_fixture(access_settings_t *settings,size_t content_bytes)
{
    access_settings_init(settings,SKAC_TARGET_ESP32);
    settings->core.policy.action_count=1;
    fill_http_request(settings,0,content_bytes);
}
int main(void)
{
    access_settings_t settings,restored;
    const char *url,*headers,*body;

    access_settings_t empty_budget;
    access_settings_init(&empty_budget,SKAC_TARGET_ESP32);
    const access_persist_budget_t empty_reserve=access_persist_budget(&empty_budget);
#if SKAC_CREDENTIAL_CAPACITY == 64u
    assert(empty_reserve.reserved_bytes==15213u);
#else
    assert(empty_reserve.reserved_bytes==22573u);
#endif
    assert(empty_reserve.http_content_bytes==0u);

    access_settings_t maximum_legacy;
    maximum_profile(&maximum_legacy,SKAC_TARGET_ESP32);
    for(size_t i=0;i<SKAC_MAX_ACTIONS;i++) {
        maximum_legacy.core.policy.actions[i].kind=SKAC_ACTION_MQTT;
        maximum_legacy.core.policy.actions[i].mqtt_reference=(uint16_t)(i+1u);
        maximum_legacy.core.policy.actions[i].output_index=0;
        maximum_legacy.core.policy.actions[i].pulse_ms=0;
    }
    assert(access_settings_validate(&maximum_legacy)==SKAC_OK);
    buffer_t maximum_legacy_image={0};size_t maximum_legacy_written=0;
    assert(access_persist_encode_stream(&maximum_legacy,write_bytes,&maximum_legacy_image,
                                        &maximum_legacy_written));
    assert(maximum_legacy_written==maximum_legacy_image.size);
    assert(empty_reserve.reserved_bytes==maximum_legacy_written);
    assert(empty_reserve.reserved_bytes<=ACCESS_PERSIST_MAX);
    /* Fill the remaining slots around the maximum admitted HTTP configuration
       and verify the real codec output never exceeds the conservative reserve. */
#if SKAC_CREDENTIAL_CAPACITY == 64u
    fill_http_request(&maximum_legacy,0,3072u);
    fill_http_request(&maximum_legacy,1,3072u);
    fill_http_request(&maximum_legacy,2,2048u);
    for(size_t i=0;i<3u;i++){
        memset(maximum_legacy.actions[i].name,'a',sizeof(maximum_legacy.actions[i].name)-1u);
        maximum_legacy.actions[i].name[sizeof(maximum_legacy.actions[i].name)-1u]=0;
    }
#else
    fill_http_request(&maximum_legacy,0,2154u);
    memset(maximum_legacy.actions[0].name,'a',sizeof(maximum_legacy.actions[0].name)-1u);
    maximum_legacy.actions[0].name[sizeof(maximum_legacy.actions[0].name)-1u]=0;
#endif
    const char *budget_error=NULL;
    const access_persist_budget_t max_with_http=access_persist_budget(&maximum_legacy);
    assert(max_with_http.reserved_bytes<=ACCESS_PERSIST_MAX);
    assert(access_persist_admit(&maximum_legacy,empty_reserve,&budget_error));
    buffer_t max_with_http_image={0};size_t max_with_http_written=0;
    assert(access_persist_encode_stream(&maximum_legacy,write_bytes,&max_with_http_image,
                                        &max_with_http_written));
    assert(max_with_http_written==max_with_http_image.size &&
           max_with_http_written==max_with_http.reserved_bytes &&
           max_with_http_written<=ACCESS_PERSIST_MAX);
    /* Replacing an MQTT slot with GPIO does not consume HTTP or reserved budget. */
    maximum_legacy.core.policy.actions[SKAC_MAX_ACTIONS-1u]=(skac_action_t){
        .id=SKAC_MAX_ACTIONS,.kind=SKAC_ACTION_PULSE,.output_index=0,.pulse_ms=1000};
    maximum_legacy.actions[SKAC_MAX_ACTIONS-1u].topic[0]=0;
    maximum_legacy.actions[SKAC_MAX_ACTIONS-1u].payload[0]=0;
    assert(access_persist_budget(&maximum_legacy).http_content_bytes==max_with_http.http_content_bytes);
    assert(access_persist_budget(&maximum_legacy).reserved_bytes==max_with_http.reserved_bytes);
    access_settings_release(&maximum_legacy);

    access_settings_t reserved_slot;
    access_settings_clone(&reserved_slot,&empty_budget);
    reserved_slot.core.policy.action_count=1;
    fill_http_request(&reserved_slot,0,512u);
    const access_persist_budget_t with_request=access_persist_budget(&reserved_slot);
    assert(with_request.http_content_bytes==512u);
    /* A larger request allocation is admitted against its v4 growth while
       legacy credential, output and action capacity stays reserved. */
    assert(with_request.reserved_bytes==empty_reserve.reserved_bytes+361u);
    access_settings_release(&reserved_slot);

    access_settings_t exact_budget,over_budget;
    make_budget_fixture(&exact_budget,3072u,3072u,2048u);
    make_budget_fixture(&over_budget,3072u,3072u,2049u);
    const access_persist_budget_t exact=access_persist_budget(&exact_budget);
    const access_persist_budget_t over=access_persist_budget(&over_budget);
    assert(exact.http_content_bytes==ACCESS_HTTP_PROFILE_CONTENT_MAX);
    assert(over.http_content_bytes==ACCESS_HTTP_PROFILE_CONTENT_MAX+1u);
    const access_persist_budget_t no_http=access_persist_budget(&empty_budget);
    budget_error=NULL;
    access_settings_t single_http_probe;
    make_single_http_fixture(&single_http_probe,2154u);
    assert(access_persist_budget(&single_http_probe).http_content_bytes==2154u);
#if SKAC_CREDENTIAL_CAPACITY == 64u
    assert(exact.reserved_bytes<ACCESS_PERSIST_MAX);
    assert(access_persist_admit(&exact_budget,no_http,&budget_error));
    assert(access_persist_admit(&single_http_probe,no_http,&budget_error));
#else
    assert(exact.reserved_bytes>ACCESS_PERSIST_MAX);
    assert(!access_persist_admit(&exact_budget,no_http,&budget_error));
    assert(budget_error&&strstr(budget_error,"24 KiB"));
#endif
    access_settings_release(&single_http_probe);
    budget_error=NULL;
    assert(!access_persist_admit(&over_budget,no_http,&budget_error));
    assert(budget_error&&strstr(budget_error,"8192-byte"));

    /* A profile already over either bound may be retained or reduced, but
       cannot grow its existing overage. Disabled HTTP actions are counted. */
    const access_persist_budget_t over_before=access_persist_budget(&over_budget);
    budget_error=NULL;
    assert(access_persist_admit(&over_budget,over_before,&budget_error));
    access_settings_t reduced_budget;
    make_budget_fixture(&reduced_budget,3072u,3072u,2048u);
    assert(access_persist_admit(&reduced_budget,over_before,&budget_error));
    access_settings_t increased_budget;
    make_budget_fixture(&increased_budget,3072u,3072u,2050u);
    assert(!access_persist_admit(&increased_budget,over_before,&budget_error));

#if SKAC_CREDENTIAL_CAPACITY != 64u
    access_settings_t exact_reserved_fit,over_reserved_fit;
    make_single_http_fixture(&exact_reserved_fit,2154u);
    make_single_http_fixture(&over_reserved_fit,2155u);
    const access_persist_budget_t exact_reserved=access_persist_budget(&exact_reserved_fit);
    assert(exact_reserved.reserved_bytes==ACCESS_PERSIST_MAX);
    assert(access_persist_admit(&exact_reserved_fit,no_http,&budget_error));
    assert(access_persist_budget(&over_reserved_fit).reserved_bytes==ACCESS_PERSIST_MAX+1u);
    assert(!access_persist_admit(&over_reserved_fit,no_http,&budget_error));
    buffer_t exact_reserved_image={0};size_t exact_reserved_written=0;
    assert(access_persist_encode_stream(&exact_reserved_fit,write_bytes,&exact_reserved_image,
                                        &exact_reserved_written));
    assert(exact_reserved_written==exact_reserved_image.size&&exact_reserved_written<ACCESS_PERSIST_MAX);
    access_settings_release(&exact_reserved_fit);
    access_settings_release(&over_reserved_fit);

    access_settings_t reserved_overage,reserved_reduced,reserved_increased;
    make_budget_fixture(&reserved_overage,1000u,1000u,1000u);
    const access_persist_budget_t reserved_before=access_persist_budget(&reserved_overage);
    assert(reserved_before.http_content_bytes==3000u);
    assert(reserved_before.reserved_bytes>ACCESS_PERSIST_MAX);
    budget_error=NULL;
    assert(!access_persist_admit(&reserved_overage,no_http,&budget_error));
    assert(budget_error&&strstr(budget_error,"24 KiB"));
    assert(access_persist_admit(&reserved_overage,reserved_before,&budget_error));
    make_budget_fixture(&reserved_reduced,999u,1000u,1000u);
    assert(access_persist_admit(&reserved_reduced,reserved_before,&budget_error));
    make_budget_fixture(&reserved_increased,1001u,1000u,1000u);
    assert(!access_persist_admit(&reserved_increased,reserved_before,&budget_error));
    access_settings_release(&reserved_overage);
    access_settings_release(&reserved_reduced);
    access_settings_release(&reserved_increased);
#endif

    /* A legacy full-capacity reservation is retained even though this profile
       has no such records today; the compact backup still redacts private
       request strings while preserving disabled action IDs. */
    assert(no_http.reserved_bytes==empty_reserve.reserved_bytes);
    buffer_t over_limit_private={0};size_t over_limit_private_written=0;
    assert(access_persist_encode_stream(&over_budget,write_bytes,&over_limit_private,
                                        &over_limit_private_written));
    access_settings_t over_limit_private_restored;
    assert(access_persist_decode(over_limit_private.bytes,over_limit_private.size,
                                 SKAC_TARGET_ESP32,&over_limit_private_restored));
    assert(access_persist_budget(&over_limit_private_restored).http_content_bytes==
           ACCESS_HTTP_PROFILE_CONTENT_MAX+1u);
    access_settings_release(&over_limit_private_restored);
    buffer_t over_limit_backup={0};size_t over_limit_written=0;
    assert(access_settings_validate(&over_budget)==SKAC_OK);
    assert(access_persist_export_stream(&over_budget,write_bytes,&over_limit_backup,&over_limit_written));
    assert(!contains(over_limit_backup.bytes,over_limit_backup.size,"http://h"));
    access_settings_t over_limit_restored;
    assert(access_persist_decode(over_limit_backup.bytes,over_limit_backup.size,
                                 SKAC_TARGET_ESP32,&over_limit_restored));
    assert(over_limit_restored.core.policy.action_count==3u);
    for(size_t i=0;i<3u;i++)
        assert(over_limit_restored.core.policy.actions[i].id==i+1u&&
               over_limit_restored.core.policy.actions[i].disabled);
    access_settings_release(&over_limit_restored);

    /* Lifecycle budget checks: disabled HTTP retention, exact ceiling
       replacement/overflow, deletion, provider conversion, GPIO/MQTT at
       ceiling, and JSON restore over an oversized profile. */
    access_settings_t ops;
    access_settings_init(&ops,SKAC_TARGET_ESP32);
    cJSON *op_edit=cJSON_Parse("{\"op\":\"template\",\"schema\":4,\"target\":\"esp32\",\"name\":\"Board\",\"gpio\":[3],\"reserved_gpio\":[],\"led\":null,\"button\":null}");
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    op_edit=cJSON_Parse("{\"op\":\"output\",\"name\":\"Relay\",\"gpio\":3,\"active_low\":false,\"enabled\":true}");
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    ops.core.policy.action_count=1;
    fill_http_request(&ops,0,1000u);
    ops.core.policy.actions[0].disabled=false;
    const access_persist_budget_t enabled_budget=access_persist_budget(&ops);
    assert(enabled_budget.http_content_bytes==1000u);
    op_edit=cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"http1\",\"enabled\":false,\"kind\":\"http\"}");
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    assert(ops.core.policy.actions[0].disabled &&
           access_persist_budget(&ops).http_content_bytes==1000u &&
           access_persist_budget(&ops).reserved_bytes==enabled_budget.reserved_bytes);
    op_edit=cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"http1\",\"enabled\":false,\"kind\":\"http\",\"method\":\"POST\",\"secrets_configured\":false}");
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    assert(access_persist_budget(&ops).http_content_bytes==0u &&
           access_persist_budget(&ops).reserved_bytes==empty_reserve.reserved_bytes);
    /* Fill to exact admitted ceiling, verify same-size replacement fits,
       +1 byte fails, GPIO/MQTT edits still fit, and delete/conversion free budget. */
#if SKAC_CREDENTIAL_CAPACITY == 64u
    ops.core.policy.action_count=3;
    fill_http_request(&ops,0,3072u);
    fill_http_request(&ops,1,3072u);
    fill_http_request(&ops,2,2048u);
    const unsigned ceiling_id=3;const size_t ceiling_tail=2048u;
#else
    ops.core.policy.action_count=1;
    fill_http_request(&ops,0,2154u);
    const unsigned ceiling_id=1;const size_t ceiling_tail=2154u;
#endif
    const access_persist_budget_t at_ceiling=access_persist_budget(&ops);
    assert(access_persist_admit(&ops,no_http,&budget_error));
    char same_url[ACCESS_HTTP_URL_MAX+1u],same_body[ACCESS_HTTP_BODY_MAX+1u];
    memcpy(same_url,"http://r",8u);memset(same_url+8u,'u',ACCESS_HTTP_URL_MAX-8u);same_url[ACCESS_HTTP_URL_MAX]=0;
    const size_t tail_body=ceiling_tail-ACCESS_HTTP_URL_MAX;
    memset(same_body,'b',tail_body);same_body[tail_body]=0;
    access_settings_t candidate;access_settings_clone(&candidate,&ops);
    op_edit=cJSON_CreateObject();assert(op_edit);
    cJSON_AddStringToObject(op_edit,"op","action");cJSON_AddNumberToObject(op_edit,"id",ceiling_id);
    cJSON_AddStringToObject(op_edit,"name","replaced");cJSON_AddBoolToObject(op_edit,"enabled",false);
    cJSON_AddStringToObject(op_edit,"kind","http");cJSON_AddStringToObject(op_edit,"method","POST");
    cJSON_AddStringToObject(op_edit,"url",same_url);cJSON_AddStringToObject(op_edit,"body",same_body);
    assert(access_settings_edit(&candidate,op_edit,&budget_error)==SKAC_OK);
    assert(access_persist_admit(&candidate,at_ceiling,&budget_error));
    access_settings_release(&candidate);cJSON_Delete(op_edit);
    /* One byte over ceiling on replacement must be rejected. */
    memset(same_body,'b',tail_body+1u);same_body[tail_body+1u]=0;
    access_settings_clone(&candidate,&ops);
    op_edit=cJSON_CreateObject();assert(op_edit);
    cJSON_AddStringToObject(op_edit,"op","action");cJSON_AddNumberToObject(op_edit,"id",ceiling_id);
    cJSON_AddStringToObject(op_edit,"name","overflow");cJSON_AddBoolToObject(op_edit,"enabled",false);
    cJSON_AddStringToObject(op_edit,"kind","http");cJSON_AddStringToObject(op_edit,"method","POST");
    cJSON_AddStringToObject(op_edit,"url",same_url);cJSON_AddStringToObject(op_edit,"body",same_body);
    assert(access_settings_edit(&candidate,op_edit,&budget_error)==SKAC_OK);
    budget_error=NULL;
    assert(!access_persist_admit(&candidate,at_ceiling,&budget_error)&&budget_error);
    access_settings_release(&candidate);cJSON_Delete(op_edit);
    /* GPIO and MQTT additions stay admitted at the HTTP ceiling. */
    op_edit=cJSON_Parse("{\"op\":\"action\",\"id\":0,\"name\":\"gpio\",\"kind\":\"pulse\",\"output\":\"Relay\",\"pulse_ms\":500}");
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    op_edit=cJSON_Parse("{\"op\":\"action\",\"id\":0,\"name\":\"mqtt\",\"kind\":\"mqtt\",\"topic\":\"t/1\",\"payload\":\"${event_id}\"}");
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    assert(access_persist_budget(&ops).http_content_bytes==at_ceiling.http_content_bytes &&
           access_persist_budget(&ops).reserved_bytes==at_ceiling.reserved_bytes &&
           access_persist_admit(&ops,at_ceiling,&budget_error));
    /* Provider conversion HTTP -> MQTT -> GPIO frees HTTP budget; MQTT -> HTTP charges it. */
    char convert_cmd[160];
    snprintf(convert_cmd,sizeof(convert_cmd),
             "{\"op\":\"action\",\"id\":%u,\"name\":\"now mqtt\",\"kind\":\"mqtt\",\"topic\":\"t/2\",\"payload\":\"ok\"}",ceiling_id);
    op_edit=cJSON_Parse(convert_cmd);
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    assert(access_persist_budget(&ops).http_content_bytes==at_ceiling.http_content_bytes-ceiling_tail);
    snprintf(convert_cmd,sizeof(convert_cmd),
             "{\"op\":\"action\",\"id\":%u,\"name\":\"now gpio\",\"kind\":\"on\",\"output\":\"Relay\"}",ceiling_id);
    op_edit=cJSON_Parse(convert_cmd);
    assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
    assert(access_persist_budget(&ops).http_content_bytes==at_ceiling.http_content_bytes-ceiling_tail);
    /* Deletion of an HTTP action frees its budget. */
    if(ceiling_id>1u) {
        op_edit=cJSON_Parse("{\"op\":\"delete_action\",\"id\":1}");
        assert(op_edit&&access_settings_edit(&ops,op_edit,&budget_error)==SKAC_OK);cJSON_Delete(op_edit);
        assert(access_persist_budget(&ops).http_content_bytes==3072u);
    }
    /* JSON restore redacts crafted private HTTP fields and safely replaces an oversized profile. */
    cJSON *over_json=access_settings_export(&over_budget);
    assert(over_json);
    cJSON *over_actions=cJSON_GetObjectItemCaseSensitive(over_json,"actions");
    cJSON *first_action=cJSON_GetArrayItem(over_actions,0);
    cJSON_ReplaceItemInObjectCaseSensitive(first_action,"url",cJSON_CreateString("https://crafted.example/secret"));
    cJSON_ReplaceItemInObjectCaseSensitive(first_action,"body",cJSON_CreateString("secret-body"));
    cJSON_ReplaceItemInObjectCaseSensitive(first_action,"secrets_configured",cJSON_CreateBool(true));
    cJSON *json_restore_cmd=cJSON_CreateObject();
    assert(json_restore_cmd&&cJSON_AddStringToObject(json_restore_cmd,"op","restore")&&
           cJSON_AddItemToObject(json_restore_cmd,"snapshot",over_json));
    access_settings_t over_target;access_settings_clone(&over_target,&over_budget);
    const access_persist_budget_t over_target_before=access_persist_budget(&over_target);
    assert(access_settings_restore_edit(&over_target,json_restore_cmd,&budget_error)==SKAC_OK);
    cJSON_Delete(json_restore_cmd);
    assert(access_persist_budget(&over_target).http_content_bytes==0u &&
           access_persist_budget(&over_target).reserved_bytes==empty_reserve.reserved_bytes &&
           access_persist_admit(&over_target,over_target_before,&budget_error));
    for(size_t i=0;i<3u;i++)
        assert(over_target.core.policy.actions[i].id==i+1u &&
               over_target.core.policy.actions[i].disabled);
    access_settings_release(&over_target);
    access_settings_release(&ops);

    access_settings_release(&over_budget);
    access_settings_release(&exact_budget);
    access_settings_release(&reduced_budget);
    access_settings_release(&increased_budget);

    access_settings_init(&settings,SKAC_TARGET_ESP32);
    assert(skac_access_init(&settings.core,1,UINT64_C(0xc00000000001),1)==SKAC_OK);
    settings.core.policy.action_count=1;
    settings.core.policy.actions[0]=(skac_action_t){.id=1,.kind=SKAC_ACTION_HTTP,.http_reference=1};
    strcpy(settings.actions[0].name,"webhook");
    assert(access_http_pack(&settings.actions[0],ACCESS_HTTP_POST,3000,
        "https://private.example/path?token=secret","Authorization: Bearer private-token","{\"pin\":\"1234\"}"));
    settings.device_count=1;
    settings.devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=1};
    settings.core.policy.hardware_generation=settings.hardware.generation;
    settings.core.policy.credential_count=1;
    settings.core.policy.credentials[0]=(skac_credential_t){
        .id=7,.key={.keypad=settings.devices[0].id,.pairing_generation=1,
                    .method=SKAC_METHOD_FINGERPRINT,.device_reference=12},.enabled=true,.label="finger"};
    settings.core.policy.rule_count=1;
    settings.core.policy.rules[0]=(skac_rule_t){
        .id=7,.enabled=true,.event_kind=SKAC_EVENT_CREDENTIAL,.credential_id=7,
        .action_count=1,.action_ids={1}};
    assert(access_settings_validate(&settings)==SKAC_OK);
    settings.core.policy.actions[0].http_reference=2;
    assert(access_settings_validate(&settings)!=SKAC_OK);
    settings.core.policy.actions[0].http_reference=1;
    cJSON *exported=access_settings_export(&settings);
    assert(exported);
    char *json=cJSON_PrintUnformatted(exported);
    assert(json && !strstr(json,"private.example") && !strstr(json,"private-token") && !strstr(json,"1234"));
    cJSON_free(json);cJSON_Delete(exported);
    access_settings_t json_restored;
    exported=access_settings_export(&settings);
    assert(exported);
    assert(access_settings_restore(exported,SKAC_TARGET_ESP32,&json_restored)==SKAC_OK);
    cJSON_Delete(exported);
    assert(json_restored.core.policy.actions[0].disabled);
    assert(json_restored.core.policy.rules[0].enabled);
    cJSON *edit=cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"webhook\",\"enabled\":true,\"kind\":\"http\",\"method\":\"POST\",\"url\":\"\",\"headers\":\"\",\"body\":\"\",\"secrets_configured\":false}");
    const char *error=NULL;
    assert(edit && access_settings_edit(&json_restored,edit,&error)==SKAC_OK);
    cJSON_Delete(edit);
    assert(json_restored.core.policy.actions[0].disabled);
    edit=cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"renamed\",\"enabled\":false,\"kind\":\"http\",\"method\":\"PUT\",\"timeout_ms\":4500}");
    assert(edit && access_settings_edit(&settings,edit,&error)==SKAC_OK);
    cJSON_Delete(edit);
    access_http_unpack(&settings.actions[0],&url,&headers,&body);
    assert(!strcmp(settings.actions[0].name,"renamed"));
    assert(!strcmp(url,"https://private.example/path?token=secret"));
    assert(!strcmp(headers,"Authorization: Bearer private-token"));
    assert(!strcmp(body,"{\"pin\":\"1234\"}"));
    assert(settings.actions[0].http.method==ACCESS_HTTP_PUT&&settings.actions[0].http.timeout_ms==4500);
    settings.core.policy.actions[0].disabled=false;

    /* Dedicated Bearer editing stores the generated header in the existing
       packed request representation. Empty input preserves, new input replaces,
       and selecting None removes the credential. */
    access_settings_t auth_settings;access_settings_init(&auth_settings,SKAC_TARGET_ESP32);
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":0,\"name\":\"bearer\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://127.0.0.1/\",\"headers\":\"X-Keep: yes\",\"body\":\"{}\",\"auth_mode\":\"bearer\",\"bearer_token\":\"token-one\"}",&error)==SKAC_OK);
    const char *auth_url,*auth_headers,*auth_body;
    access_http_unpack(&auth_settings.actions[0],&auth_url,&auth_headers,&auth_body);
    assert(!strcmp(auth_headers,"X-Keep: yes\nAuthorization: Bearer token-one"));
    assert(!strcmp(auth_body,"{}"));
    /* An edit that leaves the token field empty keeps the saved token. */
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":1,\"name\":\"renamed bearer\",\"kind\":\"http\",\"method\":\"PUT\",\"url\":\"http://127.0.0.1/\",\"headers\":\"X-Keep: yes\",\"body\":\"{\\\"changed\\\":true}\",\"auth_mode\":\"bearer\",\"bearer_token\":\"\"}",&error)==SKAC_OK);
    access_http_unpack(&auth_settings.actions[0],NULL,&auth_headers,&auth_body);
    assert(strstr(auth_headers,"Authorization: Bearer token-one")&&!strcmp(auth_body,"{\"changed\":true}"));
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":1,\"name\":\"renamed bearer\",\"kind\":\"http\",\"method\":\"PUT\",\"url\":\"http://127.0.0.1/\",\"headers\":\"X-Keep: yes\",\"body\":\"{\\\"changed\\\":true}\",\"auth_mode\":\"bearer\",\"bearer_token\":\"token-two\"}",&error)==SKAC_OK);
    access_http_unpack(&auth_settings.actions[0],NULL,&auth_headers,NULL);
    assert(strstr(auth_headers,"Authorization: Bearer token-two")&&!strstr(auth_headers,"token-one"));
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":1,\"name\":\"renamed bearer\",\"kind\":\"http\",\"method\":\"PUT\",\"url\":\"http://127.0.0.1/\",\"headers\":\"X-Keep: yes\",\"body\":\"{}\",\"auth_mode\":\"none\"}",&error)==SKAC_OK);
    access_http_unpack(&auth_settings.actions[0],NULL,&auth_headers,NULL);
    assert(!strstr(auth_headers,"Authorization")&&!strcmp(auth_headers,"X-Keep: yes"));
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":0,\"name\":\"persist bearer\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://127.0.0.1/\",\"headers\":\"\",\"body\":\"{}\",\"auth_mode\":\"bearer\",\"bearer_token\":\"token-two\"}",&error)==SKAC_OK);

    /* Missing credentials and custom Authorization conflicts fail clearly;
       header matching is case insensitive. */
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":0,\"name\":\"missing token\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h/\",\"headers\":\"\",\"auth_mode\":\"bearer\",\"bearer_token\":\"\"}",&error)==SKAC_INVALID);
    assert(error&&strstr(error,"token"));
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":0,\"name\":\"conflict\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h/\",\"headers\":\"aUtHoRiZaTiOn: Basic abc\",\"auth_mode\":\"bearer\",\"bearer_token\":\"new-token\"}",&error)==SKAC_CONFLICT);
    assert(error&&strstr(error,"Authorization"));

    /* Legacy configured requests are recognized without modifying storage.
       Repeated or comma-combined Authorization values are explicitly ambiguous. */
    access_http_bearer_t split;
    assert(access_http_split_bearer("X-Keep: yes\nAuthorization: bEaReR legacy-token\nX-End: yes",&split));
    assert(split.line&&split.length==strlen("Authorization: bEaReR legacy-token"));
    assert(access_http_split_bearer("Authorization: Basic abc",&split)&&!split.line);
    assert(!access_http_split_bearer("Authorization: Bearer one\nauthorization: Bearer two",&split));
    assert(!access_http_split_bearer("Authorization: Basic abc, Bearer legacy-token",&split));
    access_settings_t ambiguous_legacy;access_settings_init(&ambiguous_legacy,SKAC_TARGET_ESP32);
    ambiguous_legacy.core.policy.action_count=1;
    ambiguous_legacy.core.policy.actions[0]=(skac_action_t){.id=1,.kind=SKAC_ACTION_HTTP,.http_reference=1};
    strcpy(ambiguous_legacy.actions[0].name,"legacy ambiguous");
    assert(access_http_pack(&ambiguous_legacy.actions[0],ACCESS_HTTP_GET,3000,"http://h/",
        "Authorization: Bearer one\nauthorization: Bearer two",""));
    assert(edit_http_json(&ambiguous_legacy,
        "{\"op\":\"action\",\"id\":1,\"name\":\"legacy ambiguous\",\"kind\":\"http\",\"method\":\"GET\",\"url\":\"http://h/\",\"headers\":\"\",\"auth_mode\":\"bearer\",\"bearer_token\":\"\"}",&error)==SKAC_INVALID);
    assert(error&&strstr(error,"ambiguous"));

    /* Generated credentials use the same URL/header/body limits and count
       toward both the header field ceiling and aggregate request budget. */
    char boundary_token[ACCESS_HTTP_HEADERS_MAX+1u];
    const char prefix[]="Authorization: Bearer ";
    const size_t exact_token=ACCESS_HTTP_HEADERS_MAX-(sizeof(prefix)-1u);
    memset(boundary_token,'t',exact_token);boundary_token[exact_token]=0;
    cJSON *budget=cJSON_CreateObject();assert(budget);
    assert(cJSON_AddStringToObject(budget,"op","action")&&cJSON_AddNumberToObject(budget,"id",0)&&
        cJSON_AddStringToObject(budget,"name","budget")&&cJSON_AddStringToObject(budget,"kind","http")&&
        cJSON_AddStringToObject(budget,"method","POST")&&cJSON_AddStringToObject(budget,"url","http://h")&&
        cJSON_AddStringToObject(budget,"headers","")&&cJSON_AddStringToObject(budget,"body","")&&
        cJSON_AddStringToObject(budget,"auth_mode","bearer")&&cJSON_AddStringToObject(budget,"bearer_token",boundary_token));
    assert(access_settings_edit(&auth_settings,budget,&error)==SKAC_OK);cJSON_Delete(budget);
    access_http_unpack(&auth_settings.actions[2],NULL,&auth_headers,NULL);
    assert(strlen(auth_headers)==ACCESS_HTTP_HEADERS_MAX);
    boundary_token[exact_token]='t';boundary_token[exact_token+1u]=0;
    budget=cJSON_CreateObject();assert(budget);
    assert(cJSON_AddStringToObject(budget,"op","action")&&cJSON_AddNumberToObject(budget,"id",0)&&
        cJSON_AddStringToObject(budget,"name","over header")&&cJSON_AddStringToObject(budget,"kind","http")&&
        cJSON_AddStringToObject(budget,"method","POST")&&cJSON_AddStringToObject(budget,"url","http://h")&&
        cJSON_AddStringToObject(budget,"auth_mode","bearer")&&cJSON_AddStringToObject(budget,"bearer_token",boundary_token));
    assert(access_settings_edit(&auth_settings,budget,&error)==SKAC_INVALID);cJSON_Delete(budget);
    assert(error&&strstr(error,"1024"));

    char aggregate_url[ACCESS_HTTP_URL_MAX+1u],aggregate_body_bearer[ACCESS_HTTP_BODY_MAX+1u];
    memcpy(aggregate_url,"http://h",8u);memset(aggregate_url+8u,'u',ACCESS_HTTP_URL_MAX-8u);aggregate_url[ACCESS_HTTP_URL_MAX]=0;
    /* URL 1024 + Authorization line 23 + body 2025 = exact 3072. */
    memset(aggregate_body_bearer,'b',2025u);aggregate_body_bearer[2025]=0;
    /* Exercise the aggregate ceiling with byte-exact fields via a JSON object. */
    budget=cJSON_CreateObject();assert(budget);
    assert(cJSON_AddStringToObject(budget,"op","action")&&cJSON_AddNumberToObject(budget,"id",0)&&
        cJSON_AddStringToObject(budget,"name","aggregate limit")&&cJSON_AddStringToObject(budget,"kind","http")&&
        cJSON_AddStringToObject(budget,"method","POST")&&cJSON_AddStringToObject(budget,"url",aggregate_url)&&
        cJSON_AddStringToObject(budget,"headers","")&&cJSON_AddStringToObject(budget,"body",aggregate_body_bearer)&&
        cJSON_AddStringToObject(budget,"auth_mode","bearer")&&cJSON_AddStringToObject(budget,"bearer_token","x"));
    assert(access_settings_edit(&auth_settings,budget,&error)==SKAC_OK);cJSON_Delete(budget);
    access_http_unpack(&auth_settings.actions[3],&auth_url,&auth_headers,&auth_body);
    assert(strlen(auth_url)==ACCESS_HTTP_URL_MAX&&strlen(auth_headers)==strlen(prefix)+1u&&strlen(auth_body)==2025u);
    assert(strlen(auth_url)+strlen(auth_headers)+strlen(auth_body)==ACCESS_HTTP_CONTENT_MAX);
    memset(aggregate_body_bearer,'b',2026u);aggregate_body_bearer[2026]=0;
    budget=cJSON_CreateObject();assert(budget);
    assert(cJSON_AddStringToObject(budget,"op","action")&&cJSON_AddNumberToObject(budget,"id",0)&&
        cJSON_AddStringToObject(budget,"name","aggregate over")&&cJSON_AddStringToObject(budget,"kind","http")&&
        cJSON_AddStringToObject(budget,"method","POST")&&cJSON_AddStringToObject(budget,"url",aggregate_url)&&
        cJSON_AddStringToObject(budget,"headers","")&&cJSON_AddStringToObject(budget,"body",aggregate_body_bearer)&&
        cJSON_AddStringToObject(budget,"auth_mode","bearer")&&cJSON_AddStringToObject(budget,"bearer_token","x"));
    assert(access_settings_edit(&auth_settings,budget,&error)==SKAC_INVALID);cJSON_Delete(budget);
    assert(error&&strstr(error,"combined budget"));

    /* Compact v4 persistence retains the generated Authorization line, while
       backup and ordinary configuration JSON remain redacted. */
    buffer_t auth_image={0};size_t auth_written=0;
    assert(access_persist_encode_stream(&auth_settings,write_bytes,&auth_image,&auth_written));
    assert(auth_image.bytes[4]==4&&contains(auth_image.bytes,auth_image.size,"token-two"));
    access_settings_t auth_restored;
    assert(access_persist_decode(auth_image.bytes,auth_image.size,SKAC_TARGET_ESP32,&auth_restored));
    access_http_unpack(&auth_restored.actions[1],NULL,&auth_headers,NULL);
    assert(strstr(auth_headers,"token-two"));
    buffer_t auth_backup={0};
    assert(access_persist_export_stream(&auth_settings,write_bytes,&auth_backup,&auth_written));
    assert(!contains(auth_backup.bytes,auth_backup.size,"token-two"));
    exported=access_settings_export(&auth_settings);assert(exported);
    json=cJSON_PrintUnformatted(exported);
    assert(json&&!strstr(json,"token-two")&&!strstr(json,"Authorization"));
    cJSON_free(json);cJSON_Delete(exported);
    assert(edit_http_json(&auth_settings,
        "{\"op\":\"action\",\"id\":0,\"name\":\"manual auth\",\"kind\":\"http\",\"method\":\"GET\",\"url\":\"http://h/\",\"headers\":\"Authorization: Basic supported\",\"auth_mode\":\"none\"}",&error)==SKAC_OK);
    access_http_unpack(&auth_settings.actions[4],NULL,&auth_headers,NULL);
    assert(!strcmp(auth_headers,"Authorization: Basic supported"));

#ifdef ACCESS_SETTINGS_ALLOCATOR_TEST
    char replacement_body[401];memset(replacement_body,'r',sizeof(replacement_body)-1);replacement_body[400]=0;
    cJSON *replacement=cJSON_CreateObject();
    assert(replacement&&cJSON_AddStringToObject(replacement,"op","action")&&
           cJSON_AddNumberToObject(replacement,"id",1)&&
           cJSON_AddStringToObject(replacement,"name","replacement")&&
           cJSON_AddBoolToObject(replacement,"enabled",false)&&
           cJSON_AddStringToObject(replacement,"kind","http")&&
           cJSON_AddStringToObject(replacement,"method","POST")&&
           cJSON_AddStringToObject(replacement,"url","https://replacement.example/")&&
           cJSON_AddStringToObject(replacement,"body",replacement_body));
    const size_t before_failed_edit=alloc_live;
    alloc_calls=0;alloc_fail_at=1;error=NULL;
    assert(access_settings_edit(&settings,replacement,&error)==SKAC_CAPACITY);
    alloc_fail_at=0;cJSON_Delete(replacement);
    access_http_unpack(&settings.actions[0],&url,&headers,&body);
    assert(!strcmp(url,"https://private.example/path?token=secret")&&
           !strcmp(headers,"Authorization: Bearer private-token")&&
           !strcmp(body,"{\"pin\":\"1234\"}")&&alloc_live==before_failed_edit);
#endif

    /* Long fields are held in one immutable allocation and borrowed by the
       compact stream without a transaction-sized request copy. */
    access_settings_t long_settings;access_settings_clone(&long_settings,&settings);
    access_http_release(&long_settings.actions[0]);
    char long_url[601],long_headers[601],long_body[1201];
    memcpy(long_url,"https://h/",10);memset(long_url+10,'p',sizeof(long_url)-11);long_url[sizeof(long_url)-1]=0;
    memcpy(long_headers,"X-Test: ",8);memset(long_headers+8,'h',sizeof(long_headers)-9);long_headers[sizeof(long_headers)-1]=0;
    memset(long_body,'b',sizeof(long_body)-1);long_body[sizeof(long_body)-1]=0;
    assert(access_http_pack(&long_settings.actions[0],ACCESS_HTTP_POST,3000,long_url,long_headers,long_body));
    assert(long_settings.actions[0].http.is_external);
    long_settings.core.policy.action_count=2;
    long_settings.core.policy.actions[1]=(skac_action_t){.id=2,.kind=SKAC_ACTION_HTTP,.http_reference=2,.disabled=true};
    strcpy(long_settings.actions[1].name,"second webhook");
    char second_body[801];memset(second_body,'s',sizeof(second_body)-1);second_body[sizeof(second_body)-1]=0;
    assert(access_http_pack(&long_settings.actions[1],ACCESS_HTTP_POST,3000,
                            "https://second.example/",long_headers,second_body));
    buffer_t borrowed_image={0};size_t borrowed_written=0;borrowed_bytes=0;
    assert(access_persist_encode_borrowed(&long_settings,write_bytes,write_borrowed,
                                          &borrowed_image,&borrowed_written));
    assert(borrowed_image.bytes[4]==4 && borrowed_written==borrowed_image.size);
    assert(borrowed_bytes==strlen(long_url)+2*strlen(long_headers)+strlen(long_body)+
           strlen("https://second.example/")+strlen(second_body));
    access_settings_t long_restored;
    assert(access_persist_decode(borrowed_image.bytes,borrowed_image.size,SKAC_TARGET_ESP32,&long_restored));
    assert(long_restored.actions[0].http.is_external);
    access_http_unpack(&long_restored.actions[0],&url,&headers,&body);
    assert(!strcmp(url,long_url)&&!strcmp(headers,long_headers)&&!strcmp(body,long_body));
#ifdef ACCESS_SETTINGS_ALLOCATOR_TEST
    const size_t allocations_before=alloc_live;
    alloc_calls=0;alloc_fail_at=2;
    access_settings_t allocation_failed;
    assert(!access_persist_decode(borrowed_image.bytes,borrowed_image.size,SKAC_TARGET_ESP32,&allocation_failed));
    alloc_fail_at=0;
    assert(alloc_live==allocations_before);
#endif
    buffer_t long_backup={0};
    assert(access_persist_export_stream(&long_settings,write_bytes,&long_backup,&borrowed_written));
    assert(!contains(long_backup.bytes,long_backup.size,long_url));
    assert(!contains(long_backup.bytes,long_backup.size,long_headers));
    access_settings_t long_redacted;
    assert(access_persist_decode(long_backup.bytes,long_backup.size,SKAC_TARGET_ESP32,&long_redacted));
    assert(long_redacted.core.policy.actions[0].id==settings.core.policy.actions[0].id &&
           long_redacted.core.policy.actions[0].disabled &&
           long_redacted.core.policy.actions[1].id==2 && long_redacted.core.policy.actions[1].disabled);
    access_http_data_t *pins[SKAC_MAX_ACTIONS]={0};
    pins[0]=long_settings.actions[0].http.external;
    pins[1]=long_settings.actions[1].http.external;
    access_settings_t pinned;
    assert(access_persist_decode_pinned(borrowed_image.size,SKAC_TARGET_ESP32,
        read_bytes,&borrowed_image,&pinned,pins));
    assert(pinned.actions[0].http.external==pins[0]);
    assert(pinned.actions[1].http.external==pins[1]);
    access_settings_t no_pin;
    borrowed_image.position=0;
    assert(!access_persist_decode_pinned(borrowed_image.size,SKAC_TARGET_ESP32,
        read_bytes,&borrowed_image,&no_pin,NULL));
    buffer_t corrupt_image=borrowed_image;corrupt_image.bytes[corrupt_image.size-1]^=1;
    access_settings_t failed_decode;
    assert(!access_persist_decode(corrupt_image.bytes,corrupt_image.size,SKAC_TARGET_ESP32,&failed_decode));
#ifdef ACCESS_SETTINGS_ALLOCATOR_TEST
    const size_t before_invalid=alloc_live;
    uint8_t invalid_magic[8]={0};
    assert(!access_persist_decode(invalid_magic,sizeof(invalid_magic),SKAC_TARGET_ESP32,&failed_decode));
    assert(failed_decode.core.policy.action_count==0 && alloc_live==before_invalid);
#endif

    buffer_t private_image={0};
    size_t written=0;
    assert(access_persist_encode_stream(&settings,write_bytes,&private_image,&written));
    assert(written==private_image.size);
    assert(contains(private_image.bytes,private_image.size,"private-token"));

    /* A real pre-v4 HTTP record stores the fixed 156-byte inline payload. */
    const uint8_t *name=find_bytes(private_image.bytes,private_image.size,"renamed");
    assert(name);
    const size_t after_name=(size_t)(name-private_image.bytes)+7;
    const size_t content_lengths=after_name+3;
    const size_t content_size=(size_t)private_image.bytes[content_lengths]|
        (size_t)private_image.bytes[content_lengths+1]<<8;
    const size_t header_size=(size_t)private_image.bytes[content_lengths+2]|
        (size_t)private_image.bytes[content_lengths+3]<<8;
    const size_t body_size=(size_t)private_image.bytes[content_lengths+4]|
        (size_t)private_image.bytes[content_lengths+5]<<8;
    const size_t v4_end=content_lengths+6+content_size+header_size+body_size;
    buffer_t legacy_v3={0};
    assert(write_bytes(&legacy_v3,private_image.bytes,after_name+3));
    legacy_v3.bytes[4]=3;
    assert(write_bytes(&legacy_v3,(const uint8_t *)settings.actions[0].http.data,
                       ACCESS_HTTP_DATA_SIZE));
    assert(write_bytes(&legacy_v3,private_image.bytes+v4_end,
                       private_image.size-4-v4_end));
    legacy_v3.size+=4;profile_crc(&legacy_v3);
    access_settings_t legacy_restored;
    assert(access_persist_decode(legacy_v3.bytes,legacy_v3.size,SKAC_TARGET_ESP32,&legacy_restored));
    access_http_unpack(&legacy_restored.actions[0],&url,&headers,&body);
    assert(!strcmp(url,"https://private.example/path?token=secret") &&
           !strcmp(headers,"Authorization: Bearer private-token") && !strcmp(body,"{\"pin\":\"1234\"}"));

    buffer_t backup={0};
    assert(access_persist_export_stream(&settings,write_bytes,&backup,&written));
    assert(!contains(backup.bytes,backup.size,"private.example"));
    assert(!contains(backup.bytes,backup.size,"private-token"));
    assert(!contains(backup.bytes,backup.size,"1234"));
    assert(access_persist_decode(backup.bytes,backup.size,SKAC_TARGET_ESP32,&restored));
    assert(restored.core.policy.action_count==1);
    assert(restored.core.policy.actions[0].id==1);
    assert(restored.core.policy.actions[0].kind==SKAC_ACTION_HTTP);
    assert(restored.core.policy.actions[0].disabled);
    assert(restored.core.policy.rules[0].enabled);

    access_http_unpack(&restored.actions[0],&url,&headers,&body);
    assert(!*url&&! *headers&&! *body);

    buffer_t roundtrip={0};
    assert(access_persist_encode_stream(&restored,write_bytes,&roundtrip,&written));
    access_settings_t roundtrip_settings;
    assert(access_persist_decode(roundtrip.bytes,roundtrip.size,SKAC_TARGET_ESP32,&roundtrip_settings));
    assert(roundtrip_settings.core.policy.actions[0].disabled);

    access_settings_t placeholder;access_settings_clone(&placeholder,&restored);
    placeholder.actions[0].http.method=0;
    assert(access_http_method(&placeholder.actions[0])==NULL);
    assert(access_settings_validate(&placeholder)!=SKAC_OK);
    placeholder.actions[0].http.method=ACCESS_HTTP_GET;
    placeholder.actions[0].http.timeout_ms=3000;
    access_http_release(&placeholder.actions[0]);
    memset(&placeholder.actions[0].http,0,sizeof(placeholder.actions[0].http));
    placeholder.actions[0].http.method=ACCESS_HTTP_GET;
    placeholder.actions[0].http.timeout_ms=3000;
    assert(access_settings_validate(&placeholder)==SKAC_OK);
    access_settings_release(&placeholder);

    char max_url[ACCESS_HTTP_URL_MAX+1u];
    memcpy(max_url,"http://",7);
    memset(max_url+7,'a',ACCESS_HTTP_URL_MAX-7u);
    max_url[ACCESS_HTTP_URL_MAX]=0;
    access_action_info_t max_request={0};
    assert(access_http_pack(&max_request,ACCESS_HTTP_GET,3000,max_url,"",""));
    access_http_unpack(&max_request,&url,&headers,&body);
    assert(strlen(url)==ACCESS_HTTP_URL_MAX && !*headers && !*body);
    access_http_release(&max_request);

    access_settings_t mqtt;access_settings_init(&mqtt,SKAC_TARGET_ESP32);
    mqtt.core.policy.action_count=1;
    mqtt.core.policy.actions[0]=(skac_action_t){.id=2,.kind=SKAC_ACTION_MQTT,.mqtt_reference=1,.escape_mode=SKAC_ESCAPE_JSON};
    strcpy(mqtt.actions[0].name,"template");
    strcpy(mqtt.actions[0].topic,"test/topic");strcpy(mqtt.actions[0].payload,"{\"c\":\"${credential}\"}");
    buffer_t mqtt_image={0};assert(access_persist_encode_stream(&mqtt,write_bytes,&mqtt_image,&written));
    assert(mqtt_image.bytes[4]==5);
    access_settings_t mqtt_restored;
    assert(access_persist_decode(mqtt_image.bytes,mqtt_image.size,SKAC_TARGET_ESP32,&mqtt_restored));
    assert(mqtt_restored.core.policy.actions[0].escape_mode==SKAC_ESCAPE_JSON);
    mqtt.core.policy.actions[0].escape_mode=SKAC_ESCAPE_TEXT;
    memset(&mqtt_image,0,sizeof(mqtt_image));
    assert(access_persist_encode_stream(&mqtt,write_bytes,&mqtt_image,&written));
    assert(mqtt_image.bytes[4]==2);
    assert(access_persist_decode(mqtt_image.bytes,mqtt_image.size,SKAC_TARGET_ESP32,&mqtt_restored));
    assert(mqtt_restored.core.policy.actions[0].escape_mode==SKAC_ESCAPE_TEXT);

    /* Legacy SKAP v3/v4 profiles with old MQTT expand=1 and obsolete templates
       still decode safely at boot (as Text mode, never misread as JSON). */
    mqtt.core.policy.actions[0].escape_mode=SKAC_ESCAPE_JSON;
    strcpy(mqtt.actions[0].payload,"legacy ${action_id} $$");
    memset(&mqtt_image,0,sizeof(mqtt_image));
    assert(access_persist_encode_stream(&mqtt,write_bytes,&mqtt_image,&written));
    assert(mqtt_image.bytes[4]==5);
    /* Rewrite version byte to 3 and recompute CRC to synthesize a saved v3 profile
       whose action byte held legacy expand=1 and obsolete ${action_id}. */
    mqtt_image.bytes[4]=3;
    uint32_t legacy_crc=UINT32_MAX;
    for(size_t i=0;i+4<mqtt_image.size;i++){
        legacy_crc^=mqtt_image.bytes[i];
        for(unsigned b=0;b<8;b++)legacy_crc=(legacy_crc>>1)^(0xedb88320u&(0u-(legacy_crc&1u)));
    }
    legacy_crc^=UINT32_MAX;
    mqtt_image.bytes[mqtt_image.size-4]=(uint8_t)legacy_crc;
    mqtt_image.bytes[mqtt_image.size-3]=(uint8_t)(legacy_crc>>8);
    mqtt_image.bytes[mqtt_image.size-2]=(uint8_t)(legacy_crc>>16);
    mqtt_image.bytes[mqtt_image.size-1]=(uint8_t)(legacy_crc>>24);
    assert(access_persist_decode(mqtt_image.bytes,mqtt_image.size,SKAC_TARGET_ESP32,&mqtt_restored));
    assert(mqtt_restored.core.policy.actions[0].escape_mode==SKAC_ESCAPE_TEXT);
    assert(!strcmp(mqtt_restored.actions[0].payload,"legacy ${action_id} $$"));
    assert(access_settings_invalid_template(&mqtt_restored)==0);

    access_action_info_t malformed={0};
    memset(malformed.http.data,'x',sizeof(malformed.http.data));
    access_http_unpack(&malformed,&url,&headers,&body);
    assert(!*url&&! *headers&&! *body);
    assert(!access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"http://host","Host: attacker",""));
    assert(!access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"http://user:pass@host/","",""));
    assert(!access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"http://?q=no-host","",""));
    assert(access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"https://localhost/@endpoint?to=user@example.org","",""));

    /* Enabled templates are validated at save time: exact 5 variables, backslash
       escaping, Text/JSON escaping modes, dynamic custom headers, and worst-case
       expansion bounds. */
    access_settings_t templates;access_settings_init(&templates,SKAC_TARGET_ESP32);
    const uint32_t before_revision=templates.revision;
    static const char *const rejected[]={
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"pin=${pin}\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"removed http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"${action_id}\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad hdr\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"headers\":\"X-Id: ${boot_id}\",\"body\":\"ok\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad json http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"escape_mode\":\"json\",\"body\":\"{\\\"c\\\":${credential}}\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad mqtt\",\"kind\":\"mqtt\",\"topic\":\"t\",\"payload\":\"${sequence}\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad json mqtt\",\"kind\":\"mqtt\",\"topic\":\"t\",\"escape_mode\":\"json\",\"payload\":\"plain\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"long mqtt\",\"kind\":\"mqtt\",\"topic\":\"t\",\"escape_mode\":\"json\",\"payload\":\"[\\\"${keypad}\\\",\\\"${keypad}\\\",\\\"${keypad}\\\",\\\"${keypad}\\\",\\\"${keypad}\\\"]\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad mode\",\"kind\":\"mqtt\",\"topic\":\"t\",\"escape_mode\":\"xml\",\"payload\":\"ok\"}",
    };
    for(size_t i=0;i<sizeof(rejected)/sizeof(rejected[0]);i++){
        edit=cJSON_Parse(rejected[i]);error=NULL;
        assert(edit && access_settings_edit(&templates,edit,&error)==SKAC_INVALID);
        assert(error && *error);
        assert(!templates.core.policy.action_count && templates.revision==before_revision);
        cJSON_Delete(edit);
    }
    static const char *const accepted[]={
        /* HTTP JSON mode + dynamic header + literal URL/Bearer containing ${...}. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"ok http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h/${notavar}\",\"auth_mode\":\"bearer\",\"bearer_token\":\"tok${notavar}\",\"headers\":\"X-Who: ${credential}\\nX-Lit: \\\\${keypad}\",\"escape_mode\":\"json\",\"body\":\"{\\\"c\\\":\\\"${credential}\\\",\\\"m\\\":\\\"${method}\\\",\\\"t\\\":\\\"${timestamp}\\\"}\"}",
        /* MQTT automatic substitution in Text mode with escaped literal and $$. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"ok mqtt\",\"kind\":\"mqtt\",\"topic\":\"t/${literal}\",\"payload\":\"${credential} ${keypad} \\\\${unknown} $$ $100\"}",
        /* MQTT JSON mode with all 5 variables. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"json mqtt\",\"kind\":\"mqtt\",\"topic\":\"t/json\",\"escape_mode\":\"json\",\"payload\":\"{\\\"id\\\":\\\"${event_id}\\\",\\\"c\\\":\\\"${credential}\\\",\\\"k\\\":\\\"${keypad}\\\",\\\"m\\\":\\\"${method}\\\",\\\"t\\\":\\\"${timestamp}\\\"}\"}",
        /* Disabled actions are not delivered, so they are checked when enabled. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"draft\",\"enabled\":false,\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"${pin}\"}",
    };
    for(size_t i=0;i<sizeof(accepted)/sizeof(accepted[0]);i++){
        edit=cJSON_Parse(accepted[i]);
        assert(edit && access_settings_edit(&templates,edit,&error)==SKAC_OK);
        cJSON_Delete(edit);
    }
    assert(templates.core.policy.action_count==4 && templates.core.policy.actions[3].disabled);
    assert(templates.core.policy.actions[0].escape_mode==SKAC_ESCAPE_JSON);
    assert(templates.core.policy.actions[1].escape_mode==SKAC_ESCAPE_TEXT);
    assert(templates.core.policy.actions[2].escape_mode==SKAC_ESCAPE_JSON);
    assert(access_settings_invalid_template(&templates)==SKAC_MAX_ACTIONS);
    edit=cJSON_Parse("{\"op\":\"action\",\"id\":4,\"name\":\"draft\",\"enabled\":true,\"kind\":\"http\"}");
    assert(edit && access_settings_edit(&templates,edit,&error)==SKAC_INVALID && templates.core.policy.actions[3].disabled);
    cJSON_Delete(edit);
    /* JSON restore replays each action through the same edit validation, and
       redacted JSON-mode HTTP backups restore cleanly as disabled. */
    strcpy(templates.actions[1].payload,"${action_id}");
    assert(access_settings_invalid_template(&templates)==1);
    exported=access_settings_export(&templates);
    cJSON *restore=cJSON_CreateObject();
    assert(exported && restore && cJSON_AddStringToObject(restore,"op","restore"));
    cJSON_AddItemToObject(restore,"snapshot",exported);
    access_settings_t target;access_settings_init(&target,SKAC_TARGET_ESP32);error=NULL;
    const uint32_t before=target.revision;
    assert(access_settings_edit(&target,restore,&error)==SKAC_INVALID &&
           !target.core.policy.action_count && target.revision==before);
    cJSON_Delete(restore);
    /* Control: the same snapshot restores once the template is valid, preserving escape_mode. */
    strcpy(templates.actions[1].payload,"\\${action_id}");
    exported=access_settings_export(&templates);restore=cJSON_CreateObject();
    assert(exported && restore && cJSON_AddStringToObject(restore,"op","restore"));
    cJSON_AddItemToObject(restore,"snapshot",exported);
    assert(access_settings_edit(&target,restore,&error)==SKAC_OK && target.core.policy.action_count==4);
    assert(target.core.policy.actions[0].escape_mode==SKAC_ESCAPE_JSON && target.core.policy.actions[0].disabled);
    assert(target.core.policy.actions[2].escape_mode==SKAC_ESCAPE_JSON);
    cJSON_Delete(restore);
    access_settings_t lifecycle;access_settings_clone(&lifecycle,&settings);
    const size_t lifecycle_baseline=alloc_live;
    assert(edit_http(&lifecycle,"https://short.example/","","short",&error)==SKAC_OK);
    assert(!lifecycle.actions[0].http.is_external);
    char lifecycle_url[201],lifecycle_body[201];
    memcpy(lifecycle_url,"https://long.example/",21);memset(lifecycle_url+21,'u',179);lifecycle_url[200]=0;
    memset(lifecycle_body,'b',sizeof(lifecycle_body)-1);lifecycle_body[200]=0;
    assert(edit_http(&lifecycle,lifecycle_url,"",lifecycle_body,&error)==SKAC_OK);
    assert(lifecycle.actions[0].http.is_external);
    lifecycle_body[0]='C';
    assert(edit_http(&lifecycle,lifecycle_url,"",lifecycle_body,&error)==SKAC_OK);
    access_http_unpack(&lifecycle.actions[0],NULL,NULL,&body);
    assert(!strcmp(body,lifecycle_body)&&alloc_live==lifecycle_baseline+1u);
    assert(edit_http(&lifecycle,"https://short.example/","","short",&error)==SKAC_OK);
    assert(!lifecycle.actions[0].http.is_external);
    assert(edit_http(&lifecycle,lifecycle_url,"",lifecycle_body,&error)==SKAC_OK);
    assert(lifecycle.actions[0].http.is_external);
    edit=cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"as mqtt\",\"kind\":\"mqtt\",\"topic\":\"test/topic\",\"payload\":\"ok\"}");
    assert(edit&&access_settings_edit(&lifecycle,edit,&error)==SKAC_OK);cJSON_Delete(edit);
    assert(lifecycle.core.policy.actions[0].kind==SKAC_ACTION_MQTT&&alloc_live==lifecycle_baseline);
    edit=cJSON_Parse("{\"op\":\"template\",\"schema\":4,\"target\":\"esp32\",\"name\":\"Test board\",\"gpio\":[3],\"reserved_gpio\":[],\"led\":null,\"button\":null}");
    assert(edit&&access_settings_edit(&lifecycle,edit,&error)==SKAC_OK);cJSON_Delete(edit);
    edit=cJSON_Parse("{\"op\":\"output\",\"name\":\"Gate\",\"gpio\":3,\"active_low\":false,\"enabled\":true}");
    assert(edit&&access_settings_edit(&lifecycle,edit,&error)==SKAC_OK);cJSON_Delete(edit);
    assert(edit_http(&lifecycle,lifecycle_url,"",lifecycle_body,&error)==SKAC_OK);
    edit=cJSON_Parse("{\"op\":\"action\",\"id\":1,\"name\":\"as gpio\",\"kind\":\"off\",\"output\":\"Gate\"}");
    assert(edit&&access_settings_edit(&lifecycle,edit,&error)==SKAC_OK);cJSON_Delete(edit);
    assert(lifecycle.core.policy.actions[0].kind==SKAC_ACTION_SET_INACTIVE&&alloc_live==lifecycle_baseline);

    char over_url[ACCESS_HTTP_URL_MAX+2u],field_headers[ACCESS_HTTP_HEADERS_MAX+2u];
    memcpy(over_url,"https://h/",10);memset(over_url+10,'x',sizeof(over_url)-11);over_url[sizeof(over_url)-1]=0;
    assert(edit_http(&lifecycle,over_url,"","",&error)==SKAC_INVALID&&strstr(error,"1024"));
    memcpy(field_headers,"X-Test: ",8);memset(field_headers+8,'h',sizeof(field_headers)-9);field_headers[sizeof(field_headers)-1]=0;
    assert(edit_http(&lifecycle,"https://h/",field_headers,"",&error)==SKAC_INVALID&&strstr(error,"1024"));
    char over_body[ACCESS_HTTP_BODY_MAX+2u];
    memset(over_body,'b',sizeof(over_body)-1u);over_body[sizeof(over_body)-1u]=0;
    assert(edit_http(&lifecycle,"https://h/","",over_body,&error)==SKAC_INVALID&&strstr(error,"2048"));
    char aggregate_headers[1025];memcpy(aggregate_headers,"X-Test: ",8);memset(aggregate_headers+8,'h',1016);aggregate_headers[1024]=0;
    char aggregate_body[2041];memset(aggregate_body,'b',2040);aggregate_body[2040]=0;
    assert(edit_http(&lifecycle,"https://h/",aggregate_headers,aggregate_body,&error)==SKAC_INVALID&&strstr(error,"combined budget"));
    assert(edit_http(&lifecycle,lifecycle_url,"",lifecycle_body,&error)==SKAC_OK);
    edit=cJSON_Parse("{\"op\":\"reset\"}");
    assert(edit&&access_settings_edit(&lifecycle,edit,&error)==SKAC_OK);cJSON_Delete(edit);
    assert(!lifecycle.core.policy.action_count&&alloc_live==lifecycle_baseline);
    access_settings_release(&settings);
    access_settings_release(&ambiguous_legacy);
    access_settings_release(&auth_settings);
    access_settings_release(&auth_restored);
    access_settings_release(&restored);
    access_settings_release(&roundtrip_settings);
    access_settings_release(&json_restored);
    access_settings_release(&long_settings);
    access_settings_release(&long_restored);
    access_settings_release(&pinned);
    access_settings_release(&long_redacted);
    access_settings_release(&legacy_restored);
    access_settings_release(&mqtt);
    access_settings_release(&mqtt_restored);
    access_settings_release(&templates);
    access_settings_release(&target);
    access_settings_release(&lifecycle);
#ifdef ACCESS_SETTINGS_ALLOCATOR_TEST
    assert(!alloc_live);
#endif
    return 0;
}
