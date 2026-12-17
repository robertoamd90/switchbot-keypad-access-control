// SPDX-License-Identifier: GPL-3.0-only
#include "access_view.h"
#include "access_manager.h"
#include "mqtt_manager.h"
#include "skac_hardware.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "maximum_profile.h"

// CMake maps this unit's and access_view.c's malloc/calloc/free here to inject failures.
#undef malloc
#undef calloc
#undef free
void *malloc(size_t);
void *calloc(size_t,size_t);
void free(void *);
static size_t alloc_calls,alloc_fail_at,alloc_live;
// Requested-byte accounting for the resource plan's full-capacity bounds.
// Pointers allocated elsewhere are not in the table and are ignored.
#define TRACK_MAX 4096u
static struct {void *p;size_t size;} tracked[TRACK_MAX];
static bool tracking;static size_t track_live,track_peak;
static void track_add(void *p,size_t size)
{
    if(!tracking||!p)return;
    for(size_t i=0;i<TRACK_MAX;i++)if(!tracked[i].p){tracked[i].p=p;tracked[i].size=size;
        track_live+=size;if(track_live>track_peak)track_peak=track_live;return;}
    assert(!"allocation tracking table full");
}
static void track_remove(void *p)
{
    if(!tracking||!p)return;
    for(size_t i=0;i<TRACK_MAX;i++)if(tracked[i].p==p){track_live-=tracked[i].size;tracked[i].p=NULL;return;}
}
void *skac_view_test_malloc(size_t size)
{
    if(alloc_fail_at && ++alloc_calls==alloc_fail_at)return NULL;
    void *p=malloc(size);if(p && alloc_fail_at)++alloc_live;track_add(p,size);return p;
}
void *skac_view_test_calloc(size_t count,size_t size)
{
    if(alloc_fail_at && ++alloc_calls==alloc_fail_at)return NULL;
    void *p=calloc(count,size);if(p && alloc_fail_at)++alloc_live;track_add(p,count*size);return p;
}
void skac_view_test_free(void *p){if(p && alloc_fail_at)--alloc_live;track_remove(p);free(p);}
static void track_begin(void)
{
    memset(tracked,0,sizeof(tracked));track_live=track_peak=0;tracking=true;
    cJSON_Hooks hooks={.malloc_fn=skac_view_test_malloc,.free_fn=skac_view_test_free};cJSON_InitHooks(&hooks);
}
static size_t track_end(void){tracking=false;cJSON_InitHooks(NULL);assert(!track_live);return track_peak;}

static access_settings_t live;
static access_observed_t observations[SKAC_MAX_CREDENTIALS];
static size_t observation_count,observed_calls,status_calls;
static bool snapshot_ready=true,status_ready=true,mutate_on_write,mutated,consume_instead;
static uint32_t consumed=0x5eed;
uint32_t access_manager_consumed_locked(void){return consumed;}
bool access_manager_read(bool (*reader)(const access_settings_t *,void *),void *context)
{ if(!snapshot_ready)return false;return reader(&live,context); }
bool access_manager_observed_at(size_t index,access_observed_t *out)
{
    ++observed_calls;if(index>=observation_count)return false;*out=observations[index];return true;
}
bool access_manager_status_write(access_json_callback_t write,void *ctx)
{
    ++status_calls;if(!status_ready)return false;
    char text[96];const int n=snprintf(text,sizeof(text),"{\"revision\":%lu,\"boot_id\":\"0000000000000001\",\"uptime_ms\":12345,\"mqtt_status\":\"disabled\"}",(unsigned long)live.revision);
    return write(text,(size_t)n,ctx);
}
int64_t esp_timer_get_time(void){return INT64_C(12345000);}
mqtt_status_t mqtt_get_status(void){return MQTT_STATUS_DISABLED;}
const char *mqtt_status_str(mqtt_status_t value){assert(value==MQTT_STATUS_DISABLED);return "disabled";}
skac_hardware_policy_t skac_hardware_native_policy(uint64_t exposed,uint64_t reserved,bool configured)
{
    return (skac_hardware_policy_t){.target=SKAC_TARGET_ESP32C3,.valid_gpio_mask=(UINT64_C(1)<<0)|(UINT64_C(1)<<3)|(UINT64_C(1)<<10),
        .output_gpio_mask=(UINT64_C(1)<<3)|(UINT64_C(1)<<10),.module_declared_mask=exposed,
        .extra_reserved_mask=reserved,.module_confirmed=configured};
}
typedef struct {char *body;size_t used,capacity,calls,fail_at,largest;} sink_t;
static sink_t sink_new(void)
{ sink_t s={.capacity=131072};s.body=malloc(s.capacity);assert(s.body);s.body[0]=0;return s; }
static bool collect(const char *data,size_t size,void *context)
{
    sink_t *sink=context;++sink->calls;
    if(sink->calls==sink->fail_at)return false;
    assert(size && sink->used+size<sink->capacity);
    memcpy(sink->body+sink->used,data,size);sink->used+=size;sink->body[sink->used]=0;
    if(size>sink->largest)sink->largest=size;
    if(mutate_on_write && !mutated){
        // A later policy/status revision must not rewrite the already-copied
        // configuration or admit observations from the new pairing generation.
        mutated=true;live.revision=8;live.devices[0].generation=2;
        strcpy(live.core.policy.credentials[0].label,"Changed public label");
    }
    return true;
}
static void setup(void)
{
    access_settings_init(&live,SKAC_TARGET_ESP32C3);live.revision=7;
    live.board.configured=true;strcpy(live.board.name,"Public board");live.board.gpio=(UINT64_C(1)<<0)|(UINT64_C(1)<<3)|(UINT64_C(1)<<10);
    live.board.reserved_gpio=UINT64_C(1)<<10;live.device_count=1;
    live.devices[0]=(access_device_t){.id=UINT64_C(0xc00000000001),.generation=1};
    live.core.policy.credential_count=1;
    live.core.policy.credentials[0]=(skac_credential_t){.id=1,
        .key={.keypad=live.devices[0].id,.pairing_generation=1,.method=SKAC_METHOD_FINGERPRINT,.device_reference=5},.enabled=false};
    strcpy(live.core.policy.credentials[0].label,"Original public label");
    memset(observations,0,sizeof(observations));observation_count=observed_calls=status_calls=0;
    snapshot_ready=status_ready=true;mutate_on_write=mutated=false;
}
static cJSON *parse(const sink_t *sink)
{ cJSON *json=cJSON_Parse(sink->body);assert(json);return json; }
static const cJSON *field(const cJSON *o,const char *key)
{ const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key);assert(v);return v; }
static void assert_const_json_keys(const cJSON *node)
{
    for(const cJSON *child=node?node->child:NULL;child;child=child->next){
        assert(!(child->type & cJSON_IsReference));
        if(cJSON_IsObject(node))assert(child->string && (child->type & cJSON_StringIsConst));
        else assert(cJSON_IsArray(node) && !child->string);
        if(cJSON_IsObject(child) || cJSON_IsArray(child))assert_const_json_keys(child);
    }
}
// S2b: the streamed outputs array must equal the cJSON tree it replaces in status.
static void assert_output_writer_matches(const access_output_snapshot_t *state,uint64_t now)
{
    cJSON *tree=access_output_array_json(state,now);assert(tree);
    sink_t sink=sink_new();assert(access_output_array_write(state,now,collect,&sink));
    cJSON *parsed=cJSON_ParseWithLength(sink.body,sink.used);assert(parsed);
    assert(cJSON_Compare(tree,parsed,true));
    cJSON_Delete(parsed);cJSON_Delete(tree);free(sink.body);
}
static void test_commanded_outputs(void)
{
    access_output_snapshot_t state={.boot_id=UINT64_C(0x0123456789abcdef),.revision=9,.count=2,.armed=true};
    strcpy(state.outputs[0].name,"Gate \"low\"");state.outputs[0].gpio=3;
    state.outputs[0].active_low=true;state.outputs[0].active=true;state.outputs[0].driven=true;
    state.outputs[0].pulse_deadline_ms=11000;
    strcpy(state.outputs[1].name,"Auxiliary");state.outputs[1].gpio=10;
    state.outputs[1].active=true;state.outputs[1].driven=true;
    assert_output_writer_matches(&state,10000);
    cJSON *json=access_output_snapshot_json(&state,10000);assert(json);
    const cJSON *outputs=field(json,"outputs"),*low=cJSON_GetArrayItem(outputs,0),*high=cJSON_GetArrayItem(outputs,1);
    assert_const_json_keys(json);
    assert(cJSON_GetArraySize(outputs)==2 && field(json,"revision")->valuedouble==9);
    assert(cJSON_IsTrue(field(low,"logical_on")) && cJSON_IsFalse(field(low,"commanded_high")));
    assert(cJSON_IsTrue(field(high,"logical_on")) && cJSON_IsTrue(field(high,"commanded_high")));
    assert(cJSON_IsTrue(field(low,"pulse_active")) && field(low,"pulse_remaining_ms")->valuedouble==1000);
    assert(!strcmp(field(low,"name")->valuestring,"Gate \"low\""));
    assert(!(field(low,"name")->type & cJSON_IsReference));
    assert(!(field(json,"boot_id")->type & cJSON_IsReference));
    // Both strings are owned copies: changing the source after snapshot creation
    // cannot alter the snapshot, including the escaped name when printed.
    strcpy(state.outputs[0].name,"mutated source");state.boot_id=0;
    char *printed=cJSON_PrintUnformatted(json);assert(printed);
    cJSON *roundtrip=cJSON_Parse(printed);assert(roundtrip);
    assert(!strcmp(field(cJSON_GetArrayItem(field(roundtrip,"outputs"),0),"name")->valuestring,"Gate \"low\""));
    assert(!strcmp(field(roundtrip,"boot_id")->valuestring,"0123456789abcdef"));
    cJSON_free(printed);cJSON_Delete(roundtrip);cJSON_Delete(json);
    state.fault=true;state.outputs[0].uncertain=true;state.outputs[1].disabled=true;
    state.outputs[1].driven=false;state.outputs[1].active=false;
    assert_output_writer_matches(&state,12000);
    json=access_output_snapshot_json(&state,12000);assert(json);outputs=field(json,"outputs");
    low=cJSON_GetArrayItem(outputs,0);high=cJSON_GetArrayItem(outputs,1);
    assert(cJSON_IsNull(field(low,"commanded_high")) && cJSON_IsTrue(field(low,"fault")));
    assert(field(low,"pulse_remaining_ms")->valuedouble==0);
    assert(cJSON_IsFalse(field(high,"enabled")) && cJSON_IsNull(field(high,"commanded_high")));
    cJSON_Delete(json);state.count=SKAC_MAX_OUTPUTS+1;
    assert(!access_output_snapshot_json(&state,12000));
}
static void test_output_json_allocation_failures(void)
{
    access_output_snapshot_t state={.boot_id=42,.revision=3,.count=2};
    strcpy(state.outputs[0].name,"Front door");strcpy(state.outputs[1].name,"Side door");
    cJSON_Hooks hooks={.malloc_fn=skac_view_test_malloc,.free_fn=skac_view_test_free};
    cJSON_InitHooks(&hooks);
    for(size_t failed=1;;failed++){
        alloc_calls=alloc_live=0;alloc_fail_at=failed;
        cJSON *json=access_output_snapshot_json(&state,0);
        if(json){cJSON_Delete(json);assert(!alloc_live);alloc_fail_at=0;break;}
        assert(alloc_calls==failed && !alloc_live);
    }
    cJSON_InitHooks(NULL);
}
typedef struct {uint8_t data[ACCESS_PERSIST_MAX];size_t used,calls,fail_at;} bytes_t;
static bool collect_bytes(void *context,const uint8_t *data,size_t size)
{
    bytes_t *out=context;++out->calls;
    if(out->calls==out->fail_at)return false;
    assert(size && out->used+size<=sizeof(out->data));
    memcpy(out->data+out->used,data,size);out->used+=size;return true;
}
static bool collect_mutating_bytes(void *context,const uint8_t *data,size_t size)
{
    const bool ok=collect_bytes(context,data,size);
    if(mutate_on_write&&!mutated){mutated=true;if(consume_instead)++consumed;else live.revision=8;}
    return ok;
}
static void test_backup_capture(void)
{
    // The largest supported profile is captured without a settings copy and
    // matches the canonical compact encoding byte for byte.
    snapshot_ready=true;maximum_profile(&live,SKAC_TARGET_ESP32C3);assert(access_settings_validate(&live)==SKAC_OK);
    static uint8_t expected[ACCESS_PERSIST_MAX];size_t expected_size=0,written=0;
    assert(access_persist_encode(&live,expected,sizeof(expected),&expected_size));
    static bytes_t out;memset(&out,0,sizeof(out));
    assert(access_view_backup_write(collect_bytes,&out,&written));
    assert(written==expected_size && out.used==expected_size && !memcmp(out.data,expected,expected_size));
    assert(out.calls>1 && expected_size>4*496);
    static access_settings_t restored;
    assert(access_persist_decode(out.data,out.used,SKAC_TARGET_ESP32C3,&restored));
    assert(restored.core.policy.credential_count==SKAC_MAX_CREDENTIALS && !memcmp(restored.core.policy.profiles,live.core.policy.profiles,sizeof(live.core.policy.profiles)));
    const size_t calls=out.calls;
    for(size_t failed=1;failed<=calls;failed++){
        memset(&out,0,sizeof(out));out.fail_at=failed;written=1;
        assert(!access_view_backup_write(collect_bytes,&out,&written) && written==0 && out.calls==failed);
    }
    // Every allocation failure happens before the first byte is sent and leaks nothing.
    for(size_t failed=1;;failed++){
        memset(&out,0,sizeof(out));alloc_calls=alloc_live=0;alloc_fail_at=failed;written=1;
        const bool ok=access_view_backup_write(collect_bytes,&out,&written);
        assert(!alloc_live);alloc_fail_at=0;
        // S2a: the only allocation is the fixed stream window.
        if(ok){assert(written==expected_size && failed==2);break;}
        assert(!out.calls && written==0);
    }
    for(size_t failed=1;;failed++){
        sink_t sink=sink_new();alloc_calls=alloc_live=0;alloc_fail_at=failed;
        const bool ok=access_view_write(collect,&sink,true);
        assert(!alloc_live);alloc_fail_at=0;
        if(ok){free(sink.body);break;}
        assert(!sink.calls);free(sink.body);
    }
    memset(&out,0,sizeof(out));snapshot_ready=false;
    assert(!access_view_backup_write(collect_bytes,&out,&written) && !out.calls && written==0);
    snapshot_ready=true;live.device_count=SKAC_MAX_KEYPADS+1;
    assert(!access_view_backup_write(collect_bytes,&out,&written) && !out.calls && written==0);
}
// Resource plan S0: requested heap of size-proportional serializers with the
// maximum host profile (ESP32 capacities). The bounds are regression ceilings
// recorded at 97e4715 (34,480/34,480/23,552 B) and lowered by S2a windowed streaming. Response bytes go to the caller's sink.
// +8 B in the Phase B closure: each window also checks the single-use counter.
#define VIEW_CONFIG_PEAK_MAX 2248u
#define VIEW_FULL_PEAK_MAX 2248u
#define BACKUP_PEAK_MAX 2048u
#define OUTPUTS_PEAK_MAX 10299u
// S2a: a revision change between windows stops the response instead of mixing revisions.
static void test_window_revision_change(void)
{
    maximum_profile(&live,SKAC_TARGET_ESP32);snapshot_ready=status_ready=true;observation_count=0;live.revision=7;
    sink_t sink=sink_new();mutate_on_write=true;mutated=false;
    assert(!access_view_write(collect,&sink,true));
    assert(sink.calls==1&&sink.used==2048);free(sink.body);
    static bytes_t out;memset(&out,0,sizeof(out));size_t written=1;
    maximum_profile(&live,SKAC_TARGET_ESP32);live.revision=7;mutated=false;
    assert(!access_view_backup_write(collect_mutating_bytes,&out,&written)&&written==0&&out.calls==1);
    // A single-use consumption between windows changes a credential without a
    // revision: the backup must stop too, not mix both states.
    memset(&out,0,sizeof(out));written=1;mutated=false;consume_instead=true;
    assert(!access_view_backup_write(collect_mutating_bytes,&out,&written)&&written==0&&out.calls==1);
    consume_instead=false;mutate_on_write=false;
}
// S1a: the live view carries generation-filtered observations and status only.
static void test_live_view(void)
{
    maximum_profile(&live,SKAC_TARGET_ESP32);snapshot_ready=status_ready=true;observation_count=2;
    observations[0]=(access_observed_t){.keypad=live.devices[0].id,.generation=live.devices[0].generation,.method=1,.reference=7,.sequence=3,.seen=100};
    observations[1]=observations[0];observations[1].generation++;
    sink_t sink=sink_new();track_begin();assert(access_view_live_write(collect,&sink));const size_t peak=track_end();
    cJSON *json=parse(&sink);
    assert(!cJSON_GetObjectItemCaseSensitive(json,"config")&&!cJSON_GetObjectItemCaseSensitive(json,"available_gpio"));
    assert(cJSON_GetArraySize(field(json,"observations"))==1&&field(cJSON_GetArrayItem(field(json,"observations"),0),"reference")->valuedouble==7);
    assert(field(field(json,"status"),"revision")->valuedouble==live.revision);
    printf("S1a live view requested heap at full capacity: %zu B (%zu B wire)\n",peak,sink.used);
    assert(peak<1024);cJSON_Delete(json);free(sink.body);
    snapshot_ready=false;sink=sink_new();assert(!access_view_live_write(collect,&sink)&&!sink.calls);free(sink.body);
    snapshot_ready=true;status_ready=false;sink=sink_new();assert(!access_view_live_write(collect,&sink));free(sink.body);status_ready=true;
}
static void test_full_capacity_bounds(void)
{
    snapshot_ready=status_ready=true;observation_count=0;maximum_profile(&live,SKAC_TARGET_ESP32);
    assert(access_settings_validate(&live)==SKAC_OK);
    sink_t sink=sink_new();track_begin();assert(access_view_write(collect,&sink,true));
    const size_t config_peak=track_end(),config_bytes=sink.used;free(sink.body);
    observation_count=SKAC_MAX_CREDENTIALS;
    for(size_t i=0;i<observation_count;i++)observations[i]=(access_observed_t){.keypad=live.devices[0].id,
        .generation=live.devices[0].generation,.method=(unsigned)(i%4+1),.reference=(uint32_t)i,.sequence=i+1,.seen=10000};
    sink=sink_new();track_begin();assert(access_view_write(collect,&sink,false));
    const size_t full_peak=track_end(),full_bytes=sink.used;free(sink.body);
    static bytes_t out;memset(&out,0,sizeof(out));size_t written=0;
    track_begin();assert(access_view_backup_write(collect_bytes,&out,&written));const size_t backup_peak=track_end();
    access_output_snapshot_t state={.boot_id=1,.revision=1,.count=SKAC_MAX_OUTPUTS,.armed=true};
    for(size_t i=0;i<SKAC_MAX_OUTPUTS;i++){memset(state.outputs[i].name,'O',sizeof(state.outputs[i].name)-1);
        state.outputs[i].gpio=(int8_t)i;state.outputs[i].driven=true;}
    track_begin();cJSON *json=access_output_snapshot_json(&state,0);assert(json);
    char *printed=cJSON_PrintUnformatted(json);assert(printed);const size_t outputs_bytes=strlen(printed);
    cJSON_free(printed);cJSON_Delete(json);const size_t outputs_peak=track_end();
    printf("S0 full-capacity requested heap: config view %zu B (%zu B wire), full view %zu B (%zu B wire), "
           "compact backup %zu B (%zu B wire), outputs %zu B (%zu B wire)\n",config_peak,config_bytes,
           full_peak,full_bytes,backup_peak,written,outputs_peak,outputs_bytes);
    assert(config_peak<=VIEW_CONFIG_PEAK_MAX && full_peak<=VIEW_FULL_PEAK_MAX);
    assert(backup_peak<=BACKUP_PEAK_MAX && outputs_peak<=OUTPUTS_PEAK_MAX);
}
int main(void)
{
    test_commanded_outputs();
    test_output_json_allocation_failures();
    setup();sink_t sink=sink_new();
    assert(access_view_write(collect,&sink,true));
    cJSON *json=parse(&sink),*expected=access_settings_export(&live);
    assert(expected && cJSON_Compare(json,expected,true));assert(!observed_calls && !status_calls);
    cJSON_Delete(expected);cJSON_Delete(json);free(sink.body);

    // Both views use the same configured RAM profile: live reports that the
    // request exists; an export redacts it and restores as disabled/unconfigured.
    setup();live.core.policy.action_count=1;
    live.core.policy.actions[0]=(skac_action_t){.id=1,.kind=SKAC_ACTION_HTTP,
        .http_reference=1};
    strcpy(live.actions[0].name,"Webhook");
    assert(access_http_pack(&live.actions[0],ACCESS_HTTP_GET,3000,
                            "http://private.local/","Authorization: Bearer secret",""));
    cJSON *details=NULL;const char *detail_error=NULL;
    assert(access_view_action_details(1,7,&details,&detail_error)==SKAC_OK);
    assert(field(details,"id")->valuedouble==1&&field(details,"revision")->valuedouble==7);
    assert(!strcmp(field(details,"url")->valuestring,"http://private.local/"));
    assert(!strcmp(field(details,"headers")->valuestring,""));
    assert(!strcmp(field(details,"auth_mode")->valuestring,"bearer"));
    assert(cJSON_IsTrue(field(details,"token_configured")));
    char *details_text=cJSON_PrintUnformatted(details);assert(details_text&&!strstr(details_text,"secret"));
    cJSON_free(details_text);cJSON_Delete(details);
    access_http_release(&live.actions[0]);
    assert(access_http_pack(&live.actions[0],ACCESS_HTTP_GET,3000,"http://private.local/",
        "X-One: 1\nAuthorization: Bearer secret\nX-Two: 2",""));
    assert(access_view_action_details(1,7,&details,&detail_error)==SKAC_OK);
    assert(!strcmp(field(details,"headers")->valuestring,"X-One: 1\nX-Two: 2"));cJSON_Delete(details);
    access_http_release(&live.actions[0]);
    assert(access_http_pack(&live.actions[0],ACCESS_HTTP_GET,3000,
        "http://private.local/","Authorization: Bearer secret",""));
    assert(access_view_action_details(1,6,&details,&detail_error)==SKAC_CONFLICT&&strstr(detail_error,"revision"));
    assert(access_view_action_details(2,7,&details,&detail_error)==SKAC_NOT_FOUND);
    assert(access_view_action_details(1,0,&details,&detail_error)==SKAC_INVALID);
    sink=sink_new();assert(access_view_write(collect,&sink,false));json=parse(&sink);
    const cJSON *http_action=cJSON_GetArrayItem(field(field(json,"config"),"actions"),0);
    assert(cJSON_IsTrue(field(http_action,"secrets_configured")));
    cJSON_Delete(json);free(sink.body);
    sink=sink_new();assert(access_view_write(collect,&sink,true));json=parse(&sink);
    http_action=cJSON_GetArrayItem(field(json,"actions"),0);
    assert(cJSON_IsFalse(field(http_action,"secrets_configured")));
    access_settings_t imported;
    assert(access_settings_restore(json,SKAC_TARGET_ESP32C3,&imported)==SKAC_OK);
    assert(imported.core.policy.actions[0].disabled);
    const char *import_url,*import_headers,*import_body;
    access_http_unpack(&imported.actions[0],&import_url,&import_headers,&import_body);
    assert(!*import_url && !*import_headers && !*import_body);
    cJSON_Delete(json);free(sink.body);

    // Many credentials span several serialization blocks without a full settings copy.
    setup();live.core.policy.credential_count=SKAC_MAX_CREDENTIALS;
    for(size_t i=0;i<SKAC_MAX_CREDENTIALS;i++){
        live.core.policy.credentials[i]=live.core.policy.credentials[0];live.core.policy.credentials[i].id=(uint32_t)i+1;
        live.core.policy.credentials[i].key.device_reference=(uint32_t)i+1;snprintf(live.core.policy.credentials[i].label,sizeof(live.core.policy.credentials[i].label),"Credential %zu",i);
    }
    sink=sink_new();assert(access_view_write(collect,&sink,true));assert(sink.used>4*496);
    json=parse(&sink);expected=access_settings_export(&live);
    assert(expected && cJSON_Compare(json,expected,true));
    cJSON_Delete(expected);cJSON_Delete(json);free(sink.body);

    setup();observation_count=4;
    observations[0]=(access_observed_t){.keypad=live.devices[0].id,.generation=1,.method=3,.reference=5,.sequence=10,.seen=10000};
    observations[1]=observations[0];observations[1].keypad++;
    observations[2]=observations[0];observations[2].generation=2;
    observations[3]=observations[0];observations[3].reference=6;observations[3].sequence=11;observations[3].failed=true;
    mutate_on_write=true;sink=sink_new();assert(access_view_write(collect,&sink,false));json=parse(&sink);
    assert(field(field(json,"config"),"revision")->valuedouble==7);
    assert(field(field(json,"status"),"revision")->valuedouble==8);
    const cJSON *credentials=field(field(json,"config"),"credentials");
    assert(!strcmp(field(cJSON_GetArrayItem(credentials,0),"name")->valuestring,"Original public label"));
    const cJSON *rows=field(json,"observations");assert(cJSON_GetArraySize(rows)==2);
    assert(field(cJSON_GetArrayItem(rows,0),"reference")->valuedouble==5);
    assert(field(cJSON_GetArrayItem(rows,1),"reference")->valuedouble==6);
    assert(cJSON_IsTrue(field(cJSON_GetArrayItem(rows,1),"action_failed")));
    const cJSON *pins=field(json,"available_gpio");assert(cJSON_GetArraySize(pins)==2 && cJSON_GetArrayItem(pins,0)->valuedouble==0 && cJSON_GetArrayItem(pins,1)->valuedouble==3);
    const cJSON *blocked=field(json,"gpio_unavailable");assert(cJSON_GetArraySize(blocked)==1);
    assert(field(cJSON_GetArrayItem(blocked,0),"gpio")->valuedouble==0);
    assert(!strcmp(field(cJSON_GetArrayItem(blocked,0),"reason")->valuestring,"Input-only GPIO"));
    assert(field(field(json,"status"),"uptime_ms")->valuedouble==12345);
    assert(!strstr(sink.body,"password") && !strstr(sink.body,"token") && !strstr(sink.body,"encryption_key"));
    cJSON_Delete(json);free(sink.body);

    setup();observation_count=SKAC_MAX_CREDENTIALS;
    for(size_t i=0;i<observation_count;i++)observations[i]=(access_observed_t){.keypad=live.devices[0].id,.generation=1,
        .method=(unsigned)(i%4+1),.reference=(uint32_t)i,.sequence=i+1,.seen=10000};
    sink=sink_new();assert(access_view_write(collect,&sink,false));json=parse(&sink);
    assert(cJSON_GetArraySize(field(json,"observations"))==SKAC_MAX_CREDENTIALS && observed_calls==SKAC_MAX_CREDENTIALS);
    assert(sink.largest<4096);const size_t calls=sink.calls;
    cJSON_Delete(json);
    for(size_t failed=1;failed<=calls;failed++){
        sink.used=sink.calls=0;sink.fail_at=failed;sink.body[0]=0;
        assert(!access_view_write(collect,&sink,false) && sink.calls==failed);
    }
    free(sink.body);
    setup();status_ready=false;sink=sink_new();assert(!access_view_write(collect,&sink,false));free(sink.body);
    setup();snapshot_ready=false;sink=sink_new();assert(!access_view_write(collect,&sink,false) && !sink.calls);free(sink.body);
    test_backup_capture();
    test_full_capacity_bounds();
    test_live_view();
    test_window_revision_change();
    puts("PASS access view: stable configuration revision, generation-filtered observations, bounded rows, compact backup capture and callback/allocation failures");return 0;
}
