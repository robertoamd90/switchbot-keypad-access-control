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
#include "access_snapshot.h"
#include "skac_hardware.h"
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM (-2)
#define ESP_ERR_INVALID_STATE (-3)
#define ESP_ERR_INVALID_ARG (-4)
#define ESP_ERR_INVALID_SIZE (-5)
#define ACCESS_PERSIST_CHUNK_SIZE 2048u
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
typedef int esp_err_t;
static struct {
 int mutex,edits;
 access_settings_t settings;
 uint32_t ingress_revision,storage_bytes;
 bool ready,updating,storage_error;
} app;
static bool local_locked,edit_locked,pending,apply_fail,pause_during_save;
static unsigned persistence_calls,apply_calls,commit_calls,fail_persist_call;
static access_settings_t expected,durable;
static size_t allocation_count,allocation_failure,live_allocations,largest_allocation;
static bool fail_dense;
static unsigned dense_calls,dense_allocations;
static void *candidate_malloc(size_t size){
 if(size==sizeof(access_settings_t)){++dense_allocations;return fail_dense?NULL:malloc(size);}
 assert(size==ACCESS_PERSIST_CHUNK_SIZE);return malloc(size);
}
static void candidate_free(void *value){free(value);}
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
 if(persistence_calls==fail_persist_call)return ESP_FAIL;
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
 assert(!local_locked && edit_locked && expected_revision==1 && candidate->revision==2);
 assert(app.storage_bytes>=sizeof(access_settings_t)/2u);++dense_calls;return ESP_OK;
}
'''

TESTS = r'''
static void setup(void){
 assert(!live_allocations);memset(&app,0,sizeof(app));app.mutex=1;app.edits=2;app.ready=true;
 local_locked=edit_locked=pending=apply_fail=pause_during_save=false;
 persistence_calls=apply_calls=commit_calls=fail_persist_call=0;
 allocation_count=allocation_failure=largest_allocation=0;
 fail_dense=false;dense_calls=dense_allocations=0;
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
 cJSON *value=cJSON_Parse("{\"op\":\"credential\",\"revision\":1,\"keypad\":\"C0:00:00:00:00:01\",\"generation\":11,\"method\":\"PIN\",\"reference\":4,\"name\":\"Invalid partial edit\",\"enabled\":true,\"actions\":[999]}");assert(value);
 assert(change_settings(value,&error,0)==ESP_ERR_INVALID_ARG);cJSON_Delete(value);assert_released();
 assert(!memcmp(&app.settings,&expected,sizeof(expected)) && !persistence_calls && !apply_calls);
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
static void test_profile_budget(void){
 setup();
 for(unsigned id=1;id<=11;id++)add_http(id,ACCESS_HTTP_BODY_MAX);
 access_settings_clone(&expected,&app.settings);
 cJSON *value=command(),*body=cJSON_CreateString("");
 assert(value&&body);
 char content[ACCESS_HTTP_BODY_MAX+1];memset(content,'a',sizeof(content)-1u);content[sizeof(content)-1u]=0;
 assert(cJSON_SetValuestring(body,content));
 assert(cJSON_SetValuestring(cJSON_GetObjectItemCaseSensitive(value,"kind"),"http"));
 cJSON_DeleteItemFromObjectCaseSensitive(value,"topic");
 cJSON_DeleteItemFromObjectCaseSensitive(value,"payload");
 assert(cJSON_AddStringToObject(value,"method","POST") &&
        cJSON_AddStringToObject(value,"url","http://example.invalid/") &&
        cJSON_AddItemToObject(value,"body",body));
 const char *error=NULL;
 assert(change_settings(value,&error,0)==ESP_ERR_INVALID_SIZE && strstr(error,"24 KiB"));
 assert_released();
 assert(!persistence_calls && !apply_calls && app.settings.revision==1);
 assert(!memcmp(&app.settings,&expected,sizeof(expected)));
 cJSON_Delete(value);access_settings_release(&app.settings);access_settings_release(&expected);
}
int main(void){test_success_and_storage_failure();test_activation_and_rollback_failure();test_every_allocation_and_invalid_edit();test_adaptive_dense_candidate_and_fragmentation();test_external_rollback();test_profile_budget();puts("PASS exact ordinary edit transaction: partial edits, allocation faults, unlocked persistence, current admission marks, activation failure, rollback, OTA pause and adaptive dense allocation");return 0;}
'''


def main() -> None:
    source = SOURCE.read_text()
    count = extract_function(source, "static bool access_persist_count(void *context,")
    body = extract_function(
        source,
        "static esp_err_t change_settings(const cJSON *command, const char **error, uint64_t forgotten)",
    )
    compile_and_run(
        PRELUDE + "\n" + count + "\n#define malloc candidate_malloc\n#define free candidate_free\n" + body + "\n#undef malloc\n#undef free\n" + TESTS,
        ("-Dmalloc=skac_snapshot_test_malloc", "-Dfree=skac_snapshot_test_free",
         str(ROOT / "components/access_manager/access_snapshot.c")),
    )


if __name__ == "__main__":
    main()
