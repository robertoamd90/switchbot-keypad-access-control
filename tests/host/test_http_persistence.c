// SPDX-License-Identifier: GPL-3.0-only
#include "access_persist.h"
#include <cJSON.h>
#include <assert.h>
#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(access_action_info_t)==ACCESS_LABEL_SIZE+ACCESS_TOPIC_SIZE+ACCESS_PAYLOAD_SIZE,
               "HTTP request storage must overlay existing MQTT buffers");

typedef struct { uint8_t bytes[ACCESS_PERSIST_MAX]; size_t size,position; } buffer_t;
static bool contains(const uint8_t *data,size_t size,const char *value)
{
    const size_t length=strlen(value);
    for(size_t i=0;i+length<=size;i++)if(!memcmp(data+i,value,length))return true;
    return false;
}
static bool write_bytes(void *context,const uint8_t *data,size_t size)
{
    buffer_t *buffer=context;
    if(size>sizeof(buffer->bytes)-buffer->size)return false;
    memcpy(buffer->bytes+buffer->size,data,size);buffer->size+=size;return true;
}
int main(void)
{
    access_settings_t settings,restored;
    const char *url,*headers,*body;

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

    buffer_t private_image={0};
    size_t written=0;
    assert(access_persist_encode_stream(&settings,write_bytes,&private_image,&written));
    assert(written==private_image.size);
    assert(contains(private_image.bytes,private_image.size,"private-token"));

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

    access_settings_t placeholder=restored;
    placeholder.actions[0].http.method=0;
    assert(access_http_method(&placeholder.actions[0])==NULL);
    assert(access_settings_validate(&placeholder)!=SKAC_OK);
    placeholder.actions[0].http.method=ACCESS_HTTP_GET;
    placeholder.actions[0].http.timeout_ms=3000;
    memset(placeholder.actions[0].http.data,0,sizeof(placeholder.actions[0].http.data));
    assert(access_settings_validate(&placeholder)==SKAC_OK);
    placeholder.actions[0].http.data[1]='x';
    assert(access_settings_validate(&placeholder)!=SKAC_OK);

    char max_url[ACCESS_HTTP_STRING_MAX+1u];
    memcpy(max_url,"http://",7);
    memset(max_url+7,'a',ACCESS_HTTP_STRING_MAX-7u);
    max_url[ACCESS_HTTP_STRING_MAX]=0;
    access_action_info_t max_request={0};
    assert(access_http_pack(&max_request,ACCESS_HTTP_GET,3000,max_url,"",""));
    access_http_unpack(&max_request,&url,&headers,&body);
    assert(strlen(url)==ACCESS_HTTP_STRING_MAX && !*headers && !*body);

    access_settings_t mqtt;access_settings_init(&mqtt,SKAC_TARGET_ESP32);
    mqtt.core.policy.action_count=1;
    mqtt.core.policy.actions[0]=(skac_action_t){.id=2,.kind=SKAC_ACTION_MQTT,.mqtt_reference=1,.expand=1};
    strcpy(mqtt.actions[0].name,"template");
    strcpy(mqtt.actions[0].topic,"test/topic");strcpy(mqtt.actions[0].payload,"template");
    buffer_t mqtt_image={0};assert(access_persist_encode_stream(&mqtt,write_bytes,&mqtt_image,&written));
    assert(mqtt_image.bytes[4]==3);
    access_settings_t mqtt_restored;
    assert(access_persist_decode(mqtt_image.bytes,mqtt_image.size,SKAC_TARGET_ESP32,&mqtt_restored));
    assert(mqtt_restored.core.policy.actions[0].expand==1);
    mqtt.core.policy.actions[0].expand=0;
    memset(&mqtt_image,0,sizeof(mqtt_image));
    assert(access_persist_encode_stream(&mqtt,write_bytes,&mqtt_image,&written));
    assert(mqtt_image.bytes[4]==2);
    assert(access_persist_decode(mqtt_image.bytes,mqtt_image.size,SKAC_TARGET_ESP32,&mqtt_restored));
    assert(mqtt_restored.core.policy.actions[0].expand==0);

    access_action_info_t malformed={0};
    memset(malformed.http.data,'x',sizeof(malformed.http.data));
    access_http_unpack(&malformed,&url,&headers,&body);
    assert(!*url&&! *headers&&! *body);
    assert(!access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"http://host","Host: attacker",""));
    assert(!access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"http://user:pass@host/","",""));
    assert(!access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"http://?q=no-host","",""));
    assert(access_http_pack(&malformed,ACCESS_HTTP_GET,3000,"https://localhost/@endpoint?to=user@example.org","",""));

    /* Enabled templates are rejected at save time instead of being dropped at
       every run: unknown references and worst-case expansion overflow. */
    access_settings_t templates;access_settings_init(&templates,SKAC_TARGET_ESP32);
    const uint32_t before_revision=templates.revision;
    static const char *const rejected[]={
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"pin=${pin}\"}",
        /* 4 x 37 + 5 = 153 bytes: one over the 152-byte runtime body. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"long http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"${event_id}${event_id}${event_id}${event_id}$$pins\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"bad mqtt\",\"kind\":\"mqtt\",\"topic\":\"t\",\"payload\":\"${keypad}\",\"expand\":true}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"long mqtt\",\"kind\":\"mqtt\",\"topic\":\"t\",\"payload\":\"${event_id}${event_id}${event_id}\",\"expand\":true}",
    };
    for(size_t i=0;i<sizeof(rejected)/sizeof(rejected[0]);i++){
        edit=cJSON_Parse(rejected[i]);error=NULL;
        assert(edit && access_settings_edit(&templates,edit,&error)==SKAC_INVALID);
        assert(error && strstr(error,"unknown ${...} variable") && strstr(error,"when expanded"));
        assert(!templates.core.policy.action_count && templates.revision==before_revision);
        cJSON_Delete(edit);
    }
    static const char *const accepted[]={
        /* Exactly 152 bytes at the worst case. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"ok http\",\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"${event_id}${event_id}${event_id}${event_id}$$pin\"}",
        "{\"op\":\"action\",\"id\":0,\"name\":\"ok mqtt\",\"kind\":\"mqtt\",\"topic\":\"t\",\"payload\":\"${event_id}${event_id}\",\"expand\":true}",
        /* Literal MQTT payloads are never expanded and keep their exact text. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"literal\",\"kind\":\"mqtt\",\"topic\":\"t\",\"payload\":\"${keypad}\"}",
        /* Disabled actions are not delivered, so they are checked when enabled. */
        "{\"op\":\"action\",\"id\":0,\"name\":\"draft\",\"enabled\":false,\"kind\":\"http\",\"method\":\"POST\",\"url\":\"http://h\",\"body\":\"${pin}\"}",
    };
    for(size_t i=0;i<sizeof(accepted)/sizeof(accepted[0]);i++){
        edit=cJSON_Parse(accepted[i]);
        assert(edit && access_settings_edit(&templates,edit,&error)==SKAC_OK);
        cJSON_Delete(edit);
    }
    assert(templates.core.policy.action_count==4 && templates.core.policy.actions[3].disabled);
    assert(access_settings_invalid_template(&templates)==SKAC_MAX_ACTIONS);
    edit=cJSON_Parse("{\"op\":\"action\",\"id\":4,\"name\":\"draft\",\"enabled\":true,\"kind\":\"http\"}");
    assert(edit && access_settings_edit(&templates,edit,&error)==SKAC_INVALID && templates.core.policy.actions[3].disabled);
    cJSON_Delete(edit);
    /* JSON restore replays each action through the same edit validation. */
    templates.core.policy.actions[1].expand=1;strcpy(templates.actions[1].payload,"${keypad}");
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
    /* Control: the same snapshot restores once the template is valid. */
    templates.core.policy.actions[1].expand=0;
    exported=access_settings_export(&templates);restore=cJSON_CreateObject();
    assert(exported && restore && cJSON_AddStringToObject(restore,"op","restore"));
    cJSON_AddItemToObject(restore,"snapshot",exported);
    assert(access_settings_edit(&target,restore,&error)==SKAC_OK && target.core.policy.action_count==4);
    cJSON_Delete(restore);
    return 0;
}
