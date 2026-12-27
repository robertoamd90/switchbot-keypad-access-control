#!/usr/bin/env python3
"""Exercise the exact ordinary-edit transaction with synthetic local ownership."""
from test_persist_transaction import ROOT, SOURCE, compile_and_run, extract_function

PRELUDE = r'''
#undef malloc
#undef free
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "access_persist.h"
#include "access_snapshot.h"
#include "skac_hardware.h"
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM (-2)
#define ESP_ERR_INVALID_STATE (-3)
#define ESP_ERR_INVALID_ARG (-4)
#define ESP_ERR_INVALID_SIZE (-5)
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE (-6)
#define ACCESS_PERSIST_CHUNK_SIZE 2048u
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
typedef int esp_err_t;
static struct {
 int mutex,edits;
 access_settings_t settings;
 uint32_t ingress_revision,storage_bytes,consumed;
 bool ready,updating,storage_error;
} app;
static bool local_locked,edit_locked,pending,apply_fail,pause_during_save,nvs_no_space;
static unsigned persistence_calls,apply_calls,commit_calls,fail_persist_call;
static access_settings_t expected,durable;
static size_t allocation_count,allocation_failure,live_allocations,largest_allocation;
static bool fail_dense;
static unsigned dense_calls,dense_allocations;
static size_t last_dense_http_bytes;
static void *candidate_malloc(size_t size){
 if(size==sizeof(access_settings_t)){++dense_allocations;return fail_dense?NULL:malloc(size);}
 assert(size==ACCESS_PERSIST_CHUNK_SIZE);return malloc(size);
}
static void candidate_free(void *value){free(value);}
// Report room for the dense candidate so the malloc-failure fallback stays exercised.
#define MALLOC_CAP_8BIT 0
static size_t heap_caps_get_largest_free_block(unsigned caps){(void)caps;return SIZE_MAX;}
void *skac_snapshot_test_malloc(size_t size){
 ++allocation_count;if(size>largest_allocation)largest_allocation=size;
 if(allocation_failure==allocation_count)return NULL;
 void *value=malloc(size);if(value)++live_allocations;return value;
}
void skac_snapshot_test_free(void *value){if(value){assert(live_allocations);--live_allocations;}free(value);}
static int xSemaphoreTake(int semaphore,uint32_t wait){
 bool *locked=semaphore==app.mutex?&local_locked:&edit_locked;
 if(*locked){assert(wait==0);return 0;}*locked=true;return pdTRUE;
}
static void xSemaphoreGive(int semaphore){bool *locked=semaphore==app.mutex?&local_locked:&edit_locked;assert(*locked);*locked=false;}
static bool firmware_pending_verify(void){return pending;}
static bool board_capable(const access_settings_t *settings){return settings->hardware.target==SKAC_TARGET_ESP32;}
static skac_hardware_policy_t hardware_policy(const access_settings_t *settings){return (skac_hardware_policy_t){.target=settings->hardware.target};}
// GPIO capability validation has its own pure/native tests. This test watches
// transactional ownership and never calls a physical provider.
skac_result_t skac_hardware_validate(const skac_config_t *config,const skac_hardware_policy_t *policy,skac_pin_error_t *error){(void)policy;(void)error;return skac_config_validate(config);}
static esp_err_t persist_profile(const access_settings_t *settings,const access_snapshot_t *image,uint8_t *chunk){
 assert(!settings && image && chunk && !local_locked && edit_locked);
 ++persistence_calls;
 if(persistence_calls==1){
  assert(!memcmp(&app.settings,&expected,sizeof(expected))); // preview fully rolled back before flash
  // Local events and output ticks can run throughout storage. Admission marks
  // must survive subsequent activation or rollback.
  ++app.settings.core.last_sequence;app.settings.core.last_monotonic_ms+=7;
  expected.core.last_sequence=app.settings.core.last_sequence;
  expected.core.last_monotonic_ms=app.settings.core.last_monotonic_ms;
  if(pause_during_save)app.updating=true;
 }
 if(persistence_calls==fail_persist_call)return nvs_no_space?ESP_ERR_NVS_NOT_ENOUGH_SPACE:ESP_FAIL;
 assert(access_snapshot_restore(image,SKAC_TARGET_ESP32,&durable));
 return ESP_OK;
}
static skac_result_t apply_settings(const access_settings_t *candidate){
 assert(local_locked && edit_locked && persistence_calls==1);
 assert(candidate==&app.settings);++apply_calls;
 assert(!memcmp(&candidate->core,&expected.core,offsetof(skac_access_t,policy)));
 if(apply_fail)return SKAC_PROVIDER_ERROR;
 app.settings.core.revision=candidate->revision;
 app.ingress_revision=candidate->revision;
 return SKAC_OK;
}
static void settings_committed_locked(const cJSON *command,uint64_t forgotten){
 (void)command;(void)forgotten;assert(local_locked && edit_locked);++commit_calls;app.storage_error=false;
}
static esp_err_t commit_candidate(access_settings_t *candidate,uint32_t expected_revision,const cJSON *command,uint64_t forgotten,const char **error){
 (void)command;(void)forgotten;(void)error;
 assert(!local_locked && edit_locked && candidate->revision==expected_revision+1u);
 last_dense_http_bytes=access_persist_budget(candidate).http_content_bytes;
 ++dense_calls;return ESP_OK;
}
static esp_err_t prepare_restored_profile(access_settings_t *candidate,uint32_t revision,
 const skac_config_t *previous_hardware,const access_device_t *devices,size_t device_count,
 const char **error);
'''

TESTS = r'''
static void setup(void){
 assert(!live_allocations);memset(&app,0,sizeof(app));app.mutex=1;app.edits=2;app.ready=true;
 local_locked=edit_locked=pending=apply_fail=pause_during_save=nvs_no_space=false;
 persistence_calls=apply_calls=commit_calls=fail_persist_call=0;
 allocation_count=allocation_failure=largest_allocation=0;
 fail_dense=false;dense_calls=dense_allocations=0;last_dense_http_bytes=SIZE_MAX;
 access_settings_init(&app.settings,SKAC_TARGET_ESP32);
 app.settings.device_count=2;
 app.settings.devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=11};
 app.settings.devices[1]=(access_device_t){.id=UINT64_C(0xc00000000002),.generation=22};
 // Nonserialized fields, unused binding slots and padding must all survive a
 // reversible preview. The codec intentionally doesn't carry these bytes.
 memset(&app.settings.core,0xa5,offsetof(skac_access_t,policy));
 app.settings.core.boot_id=71;app.settings.core.revision=1;
 app.settings.core.keypad=app.settings.devices[0].id;app.settings.core.pairing_generation=11;
 app.settings.core.last_sequence=42;app.settings.core.last_monotonic_ms=84;
 app.settings.core.keypad_count=2;
 app.settings.core.keypads[0].keypad=app.settings.devices[0].id;app.settings.core.keypads[0].generation=11;
 app.settings.core.keypads[1].keypad=app.settings.devices[1].id;app.settings.core.keypads[1].generation=22;
 app.ingress_revision=app.settings.revision;expected=durable=app.settings;
}
static cJSON *command(void){cJSON *value=cJSON_Parse("{\"op\":\"action\",\"revision\":1,\"id\":0,\"name\":\"Public action\",\"kind\":\"mqtt\",\"topic\":\"public/test\",\"payload\":\"fixture\"}");assert(value);return value;}
static void assert_released(void){assert(!local_locked && !edit_locked && !live_allocations);assert(largest_allocation<=ACCESS_SNAPSHOT_BLOCK_SIZE+3*sizeof(void *));}
static void test_success_and_storage_failure(void){
 for(unsigned fail=0;fail<2;fail++){
  setup();fail_persist_call=fail;cJSON *value=command();const char *error=NULL;
  const esp_err_t result=change_settings(value,&error,0);cJSON_Delete(value);assert_released();
  assert(persistence_calls==1);
  if(fail){assert(result==ESP_FAIL && !apply_calls && !commit_calls);assert(!memcmp(&app.settings,&expected,sizeof(expected)));assert(app.ingress_revision==1);}
  else{assert(result==ESP_OK && apply_calls==1 && commit_calls==1);assert(app.settings.revision==2 && app.ingress_revision==2 && durable.revision==2);assert(app.settings.core.last_sequence==43 && app.settings.core.last_monotonic_ms==91);assert(app.settings.core.keypad_count==2 && app.settings.core.keypads[1].generation==22);}
 }
}
static void test_activation_and_rollback_failure(void){
 for(unsigned rollback_fail=0;rollback_fail<2;rollback_fail++){
  setup();apply_fail=true;fail_persist_call=rollback_fail?2:0;cJSON *value=command();const char *error=NULL;
  assert(change_settings(value,&error,0)==ESP_FAIL);cJSON_Delete(value);assert_released();
  assert(persistence_calls==2 && apply_calls==1 && !commit_calls);
  assert(!memcmp(&app.settings,&expected,sizeof(expected)) && app.ingress_revision==1);
  assert(app.storage_error==(rollback_fail!=0));
  if(rollback_fail)assert(strstr(error,"rollback"));else assert(durable.revision==1);
 }
 setup();pause_during_save=true;cJSON *value=command();const char *error=NULL;
 assert(change_settings(value,&error,0)==ESP_ERR_INVALID_STATE);cJSON_Delete(value);assert_released();
 assert(!apply_calls && persistence_calls==2 && durable.revision==1);
 assert(!memcmp(&app.settings,&expected,sizeof(expected)) && app.updating);
}
static void test_every_allocation_and_invalid_edit(void){
 bool reached_success=false;
 for(size_t fail=1;fail<20;fail++){
  setup();allocation_failure=fail;cJSON *value=command();const char *error=NULL;
  const esp_err_t result=change_settings(value,&error,0);cJSON_Delete(value);assert_released();
  if(allocation_count<fail){assert(result==ESP_OK);reached_success=true;break;}
  assert(result==ESP_ERR_NO_MEM && !apply_calls && !persistence_calls);
  assert(!memcmp(&app.settings,&expected,sizeof(expected)) && app.ingress_revision==1);
 }
 assert(reached_success);
 setup();const char *error=NULL;
 cJSON *value=cJSON_Parse("{\"op\":\"credential\",\"revision\":1,\"keypad\":\"C0:00:00:00:00:01\",\"generation\":11,\"method\":\"PIN\",\"reference\":4,\"name\":\"Invalid partial edit\",\"enabled\":true,\"actions\":[999],\"consumed\":0}");assert(value);
 assert(change_settings(value,&error,0)==ESP_ERR_INVALID_ARG);cJSON_Delete(value);assert_released();
 assert(!memcmp(&app.settings,&expected,sizeof(expected)) && !persistence_calls && !apply_calls);
 // A credential editor opened before a single-use consumption (or without the token) is stale.
 for(int stale=0;stale<2;stale++){
  setup();app.consumed=1;value=cJSON_Parse(stale?"{\"op\":\"credential\",\"revision\":1,\"consumed\":0}":"{\"op\":\"credential\",\"revision\":1}");assert(value);
  assert(change_settings(value,&error,0)==ESP_ERR_INVALID_STATE&&!strcmp(error,"Not saved: the configuration changed. Refresh and try again."));cJSON_Delete(value);assert_released();
  assert(!memcmp(&app.settings,&expected,sizeof(expected)) && !persistence_calls);app.consumed=0;
 }
 setup();value=command();cJSON_ReplaceItemInObject(value,"revision",cJSON_CreateNumber(0));
 assert(change_settings(value,&error,0)==ESP_ERR_INVALID_STATE);cJSON_Delete(value);assert_released();assert(!allocation_count);
 setup();edit_locked=true;value=command();assert(change_settings(value,&error,0)==ESP_ERR_INVALID_STATE);cJSON_Delete(value);assert(edit_locked && !local_locked && !allocation_count);edit_locked=false;
}
static void test_adaptive_dense_candidate_and_fragmentation(void){
 for(unsigned fragmented=0;fragmented<2;fragmented++){
  setup();app.storage_bytes=sizeof(access_settings_t);fail_dense=fragmented!=0;
  cJSON *value=command();const char *error=NULL;
  assert(change_settings(value,&error,0)==ESP_OK);cJSON_Delete(value);assert_released();
  assert(dense_allocations==1);
  if(fragmented)assert(!dense_calls && allocation_count && persistence_calls==1 && apply_calls==1);
  else assert(dense_calls==1 && !allocation_count && !persistence_calls);
 }
}
static void add_http(unsigned id,size_t length){
 char body[ACCESS_HTTP_BODY_MAX+1];memset(body,'a',length);body[length]=0;
 const size_t index=app.settings.core.policy.action_count++;
 skac_action_t *action=&app.settings.core.policy.actions[index];
 *action=(skac_action_t){.id=id,.kind=SKAC_ACTION_HTTP,.http_reference=(uint16_t)(index+1)};
 snprintf(app.settings.actions[index].name,sizeof(app.settings.actions[index].name),"Request %u",id);
 assert(access_http_pack(&app.settings.actions[index],ACCESS_HTTP_POST,3000,"http://example.invalid/","",body));
}
static bool count_bytes(void *context,const uint8_t *data,size_t size){(void)data;*(size_t *)context+=size;return true;}
static size_t compact_size(const access_settings_t *settings){
 size_t count=0,written=0;assert(access_persist_encode_stream(settings,count_bytes,&count,&written));
 assert(count==written);return count;
}
static void replace_last_http_body(size_t length){
 const size_t index=11;char body[ACCESS_HTTP_BODY_MAX+1];memset(body,'a',length);body[length]=0;
 access_http_release(&app.settings.actions[index]);
 snprintf(app.settings.actions[index].name,sizeof(app.settings.actions[index].name),"Request 12");
 assert(access_http_pack(&app.settings.actions[index],ACCESS_HTTP_POST,3000,
                         "http://example.invalid/","",body));
}
static cJSON *http_command(size_t body_length){
 cJSON *value=command(),*body=cJSON_CreateString("");assert(value&&body);
 char content[ACCESS_HTTP_BODY_MAX+1];memset(content,'a',body_length);content[body_length]=0;
 assert(cJSON_SetValuestring(body,content));
 assert(cJSON_SetValuestring(cJSON_GetObjectItemCaseSensitive(value,"kind"),"http"));
 cJSON_DeleteItemFromObjectCaseSensitive(value,"topic");
 cJSON_DeleteItemFromObjectCaseSensitive(value,"payload");
 assert(cJSON_AddStringToObject(value,"method","POST") &&
        cJSON_AddStringToObject(value,"url","http://example.invalid/") &&
        cJSON_AddItemToObject(value,"body",body));
 return value;
}
static void test_external_rollback(void){
 for(unsigned failure=0;failure<3;failure++){
  setup();add_http(1,ACCESS_HTTP_BODY_MAX);
  access_http_data_t *request=app.settings.actions[0].http.external;
  access_settings_clone(&expected,&app.settings);
  cJSON *value=cJSON_Parse("{\"op\":\"delete_action\",\"revision\":1,\"id\":1}");assert(value);
  allocation_failure=failure==0?5:0;
  fail_persist_call=failure==1?1:0;apply_fail=failure==2;
  const char *error=NULL;const esp_err_t result=change_settings(value,&error,0);
  assert(result==(failure==0?ESP_ERR_NO_MEM:ESP_FAIL));assert_released();
  assert(app.settings.actions[0].http.external==request);
  assert(app.settings.revision==1 && !commit_calls && app.ingress_revision==1);
  assert(persistence_calls==failure && apply_calls==(failure==2));
  if(failure==2)assert(durable.actions[0].http.external==request);
  cJSON_Delete(value);access_settings_release(&app.settings);
  access_settings_release(&expected);access_settings_release(&durable);
 }
}
static void test_aggregate_and_reserve_admission(void){
 // Aggregate rejection is applied before both the sparse transaction and the
 // dense-candidate commit path. The old profile and its private strings stay intact.
 for(unsigned dense=0;dense<2;dense++){
  setup();app.storage_bytes=dense?sizeof(access_settings_t):0;
  for(unsigned id=1;id<=3;id++)add_http(id,ACCESS_HTTP_BODY_MAX);
  access_settings_clone(&expected,&app.settings);
  const access_http_data_t *saved=app.settings.actions[0].http.external;
  cJSON *value=http_command(ACCESS_HTTP_BODY_MAX);const char *error=NULL;
  assert(change_settings(value,&error,0)==ESP_ERR_INVALID_SIZE && strstr(error,"8192-byte"));
  cJSON_Delete(value);assert_released();
  assert(!persistence_calls && !apply_calls && !commit_calls && !dense_calls);
  assert(app.settings.revision==1 && app.settings.actions[0].http.external==saved);
  assert(!memcmp(&app.settings,&expected,sizeof(expected)));
  access_settings_release(&app.settings);access_settings_release(&expected);
 }
 // Four requests (SKAP v10 leaves 6247 B of ESP32 headroom) exceed the reserved
 // worst-case profile capacity while remaining below the aggregate HTTP content cap. This must also stop before
 // NVS or activation in both transaction paths.
 for(unsigned dense=0;dense<2;dense++){
  setup();app.storage_bytes=dense?sizeof(access_settings_t):0;
  add_http(1,ACCESS_HTTP_BODY_MAX);add_http(2,ACCESS_HTTP_BODY_MAX);add_http(3,800);
  access_settings_clone(&expected,&app.settings);
  cJSON *value=http_command(ACCESS_HTTP_BODY_MAX);const char *error=NULL;
  const esp_err_t result=change_settings(value,&error,0);
  assert(result==ESP_ERR_INVALID_SIZE && strstr(error,"reserving"));
  cJSON_Delete(value);assert_released();
  assert(!persistence_calls && !apply_calls && !commit_calls && !dense_calls);
  assert(app.settings.revision==1 && app.settings.core.policy.action_count==3);
  assert(!memcmp(&app.settings,&expected,sizeof(expected)));
  access_settings_release(&app.settings);access_settings_release(&expected);
 }
}
static void test_grandfathered_recovery(void){
 // Existing profiles above both new limits remain readable and can make a
 // reducing change even while their resulting totals still exceed the limits.
 setup();for(unsigned id=1;id<=11;id++)add_http(id,ACCESS_HTTP_BODY_MAX);
 access_settings_clone(&expected,&app.settings);
 cJSON *value=cJSON_Parse("{\"op\":\"delete_action\",\"revision\":1,\"id\":1}");assert(value);
 const char *error=NULL;
 assert(change_settings(value,&error,0)==ESP_OK);cJSON_Delete(value);assert_released();
 assert(persistence_calls==1 && apply_calls==1 && commit_calls==1);
 assert(app.settings.core.policy.action_count==10 && app.settings.revision==2);
 const access_persist_budget_t after=access_persist_budget(&app.settings);
 assert(after.http_content_bytes>ACCESS_HTTP_PROFILE_CONTENT_MAX);
 assert(after.reserved_bytes>ACCESS_PERSIST_MAX);
 access_settings_release(&app.settings);access_settings_release(&expected);access_settings_release(&durable);
}
static void test_legacy_codec_limit_remains_authoritative(void){
 setup();for(unsigned id=1;id<=11;id++)add_http(id,ACCESS_HTTP_BODY_MAX);add_http(12,0);
 const size_t initial_size=compact_size(&app.settings);
 const size_t body_length=ACCESS_PERSIST_MAX-initial_size;
 assert(body_length<=ACCESS_HTTP_BODY_MAX);
 replace_last_http_body(body_length);
 // v4 uses fixed-width lengths, so these body bytes take the valid legacy
 // profile exactly to the independent codec boundary in one measured encode.
 assert(compact_size(&app.settings)==ACCESS_PERSIST_MAX);
 access_settings_clone(&expected,&app.settings);
 const access_persist_budget_t previous=access_persist_budget(&app.settings);
 cJSON *value=cJSON_Parse("{\"op\":\"action\",\"revision\":1,\"id\":1,\"name\":\"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstu\",\"kind\":\"http\"}");assert(value);
 const char *error=NULL;
 // The old profile is grandfathered because neither budget increased, but
 // its encoded compact image still cannot cross the hard 24 KiB codec bound.
 assert(change_settings(value,&error,0)==ESP_ERR_INVALID_SIZE && strstr(error,"24 KiB"));
 assert(access_persist_budget(&app.settings).http_content_bytes==previous.http_content_bytes);
 assert(access_persist_budget(&app.settings).reserved_bytes==previous.reserved_bytes);
 cJSON_Delete(value);assert_released();
 assert(!persistence_calls && !apply_calls && app.settings.revision==1);
 assert(!memcmp(&app.settings,&expected,sizeof(expected)));
 access_settings_release(&app.settings);access_settings_release(&expected);
}
static void test_nvs_space_and_failed_replacement(void){
 // Actual NVS out-of-space error is reported distinctly and preserves committed
 // configuration and external allocation ownership.
 setup();add_http(1,ACCESS_HTTP_BODY_MAX);
 access_http_data_t *saved=app.settings.actions[0].http.external;
 access_settings_clone(&expected,&app.settings);
 fail_persist_call=1;nvs_no_space=true;
 cJSON *value=command();const char *error=NULL;
 assert(change_settings(value,&error,0)==ESP_ERR_NVS_NOT_ENOUGH_SPACE && strstr(error,"NVS storage space"));
 cJSON_Delete(value);assert_released();
 assert(persistence_calls==1 && !apply_calls && !commit_calls);
 assert(app.settings.revision==1 && app.settings.actions[0].http.external==saved);
 assert(!memcmp(&app.settings,&expected,sizeof(expected)));
 access_settings_release(&app.settings);access_settings_release(&expected);
 // Failed replacement of an existing external HTTP action preserves its original
 // allocation and committed state across both sparse and dense transaction paths.
 for(unsigned dense=0;dense<2;dense++){
  setup();app.storage_bytes=dense?sizeof(access_settings_t):0;
  // The replacement of action 4 exceeds the SKAP v10 reserve.
  add_http(1,ACCESS_HTTP_BODY_MAX);add_http(2,ACCESS_HTTP_BODY_MAX);add_http(3,800u);add_http(4,1000u);
  access_http_data_t *first=app.settings.actions[0].http.external;
  access_http_data_t *second=app.settings.actions[3].http.external;
  access_settings_clone(&expected,&app.settings);
  cJSON *replace=http_command(ACCESS_HTTP_BODY_MAX);
  cJSON_ReplaceItemInObjectCaseSensitive(replace,"id",cJSON_CreateNumber(4));
  const char *replace_error=NULL;
  assert(change_settings(replace,&replace_error,0)==ESP_ERR_INVALID_SIZE && strstr(replace_error,"reserving"));
  cJSON_Delete(replace);assert_released();
  assert(!persistence_calls && !apply_calls && !commit_calls && !dense_calls);
  assert(app.settings.revision==1 && app.settings.actions[0].http.external==first &&
         app.settings.actions[3].http.external==second);
  assert(!memcmp(&app.settings,&expected,sizeof(expected)));
  access_settings_release(&app.settings);access_settings_release(&expected);
 }
}
typedef struct {uint8_t bytes[ACCESS_PERSIST_MAX];size_t size,pos;} restore_buf_t;
static bool restore_write(void *context,const uint8_t *data,size_t size){
 restore_buf_t *b=context;if(b->size+size>sizeof(b->bytes))return false;
 memcpy(b->bytes+b->size,data,size);b->size+=size;return true;
}
static bool restore_read(void *context,uint8_t *data,size_t size){
 restore_buf_t *b=context;if(b->pos+size>b->size)return false;
 memcpy(data,b->bytes+b->pos,size);b->pos+=size;return true;
}
static void test_grandfathered_edits_and_restores(void){
 // Grandfathered profile allows non-HTTP edits and HTTP shrinking, blocks growth.
 setup();for(unsigned id=1;id<=5;id++)add_http(id,ACCESS_HTTP_BODY_MAX);
 access_settings_clone(&expected,&app.settings);
 cJSON *grow=http_command(ACCESS_HTTP_BODY_MAX);const char *error=NULL;
 assert(change_settings(grow,&error,0)==ESP_ERR_INVALID_SIZE && strstr(error,"8192-byte"));
 cJSON_Delete(grow);assert_released();
 assert(!memcmp(&app.settings,&expected,sizeof(expected)));
 cJSON *rename=cJSON_Parse("{\"op\":\"action\",\"revision\":1,\"id\":1,\"name\":\"Renamed\",\"enabled\":false,\"kind\":\"http\"}");assert(rename);
 assert(change_settings(rename,&error,0)==ESP_OK);cJSON_Delete(rename);assert_released();
 assert(app.settings.revision==2 && app.settings.core.policy.actions[0].disabled);
 // JSON restore over an oversized live profile redacts HTTP secrets and succeeds.
 cJSON *snapshot=access_settings_export(&app.settings);assert(snapshot);
 cJSON *restore_cmd=cJSON_CreateObject();assert(restore_cmd);
 cJSON_AddStringToObject(restore_cmd,"op","restore");
 cJSON_AddNumberToObject(restore_cmd,"revision",2);
 cJSON_AddItemToObject(restore_cmd,"snapshot",snapshot);
 assert(change_settings(restore_cmd,&error,0)==ESP_OK);cJSON_Delete(restore_cmd);assert_released();
 assert(dense_calls==1 && last_dense_http_bytes==0u);
 access_settings_release(&app.settings);access_settings_release(&expected);access_settings_release(&durable);
 // Compact binary restore (.skac) redacts private HTTP fields (even if an
 // unredacted oversized v4 blob is supplied) and admits the restored profile.
 setup();for(unsigned id=1;id<=5;id++)add_http(id,ACCESS_HTTP_BODY_MAX);
 restore_buf_t raw_over={0};size_t written=0;
 assert(access_persist_encode_stream(&app.settings,restore_write,&raw_over,&written));
 assert(written==raw_over.size);
 raw_over.pos=0;error=NULL;
 assert(access_manager_restore_stream(restore_read,&raw_over,raw_over.size,1,true,&error)==ESP_OK);
 assert(!dense_calls);
 raw_over.pos=0;error=NULL;
 assert(access_manager_restore_stream(restore_read,&raw_over,raw_over.size,1,false,&error)==ESP_OK);
 assert(dense_calls==1 && last_dense_http_bytes==0u);
 access_settings_release(&app.settings);
}
int main(void){test_success_and_storage_failure();test_activation_and_rollback_failure();test_every_allocation_and_invalid_edit();test_adaptive_dense_candidate_and_fragmentation();test_external_rollback();test_aggregate_and_reserve_admission();test_grandfathered_recovery();test_legacy_codec_limit_remains_authoritative();test_nvs_space_and_failed_replacement();test_grandfathered_edits_and_restores();puts("PASS exact ordinary edit transaction: partial edits, allocation faults, unlocked persistence, current admission marks, activation failure, rollback, OTA pause, adaptive dense allocation, profile budget admission, NVS space error and compact/JSON restore");return 0;}
'''


def main() -> None:
    source = SOURCE.read_text()
    count = extract_function(source, "static bool access_persist_count(void *context,")
    prep = extract_function(source, "static esp_err_t prepare_restored_profile(")
    restore_stream = extract_function(source, "esp_err_t access_manager_restore_stream(")
    body = extract_function(
        source,
        "static esp_err_t change_settings(const cJSON *command, const char **error, uint64_t forgotten)",
    )
    compile_and_run(
        PRELUDE + "\n" + count + "\n" + prep + "\n" + restore_stream + "\n#define malloc candidate_malloc\n#define free candidate_free\n" + body + "\n#undef malloc\n#undef free\n" + TESTS,
        ("-Dmalloc=skac_snapshot_test_malloc", "-Dfree=skac_snapshot_test_free",
         str(ROOT / "components/access_manager/access_snapshot.c")),
    )


if __name__ == "__main__":
    main()
