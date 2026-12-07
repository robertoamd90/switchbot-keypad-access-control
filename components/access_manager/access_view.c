// SPDX-License-Identifier: GPL-3.0-only
#include "access_view.h"
#include "access_manager.h"
#include "skac_hardware.h"
#include "mqtt_manager.h"
#include "esp_timer.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static bool emit(access_json_callback_t write,void *ctx,const char *s){return write(s,strlen(s),ctx);}

// Borrow a literal key and transfer ownership of the value to the object.
static bool add_output_field(cJSON *object, const char *key, cJSON *item)
{
    if (cJSON_AddItemToObjectCS(object, key, item))
        return true;
    cJSON_Delete(item);
    return false;
}

cJSON *access_output_array_json(const access_output_snapshot_t *state,uint64_t now)
{
    if(!state || state->count>SKAC_MAX_OUTPUTS)return NULL;
    cJSON *array=cJSON_CreateArray();
    if(!array)return NULL;
    for(size_t i=0;i<state->count;i++){
        cJSON *row=cJSON_CreateObject();
        if(!row || !cJSON_AddItemToArray(array,row)){cJSON_Delete(row);goto failed;}
        const uint64_t deadline=state->outputs[i].pulse_deadline_ms;
        const bool known=state->outputs[i].driven && !state->outputs[i].uncertain;
        if (!add_output_field(row, "name", cJSON_CreateString(state->outputs[i].name)) ||
            !add_output_field(row, "gpio", cJSON_CreateNumber(state->outputs[i].gpio)) ||
            !add_output_field(row, "active_low", cJSON_CreateBool(state->outputs[i].active_low)) ||
            !add_output_field(row, "enabled", cJSON_CreateBool(!state->outputs[i].disabled)) ||
            !add_output_field(row, "logical_on", cJSON_CreateBool(state->outputs[i].active)) ||
            !add_output_field(row, "command_known", cJSON_CreateBool(known)) ||
            !add_output_field(row, "commanded_high", known ?
                cJSON_CreateBool(state->outputs[i].active != state->outputs[i].active_low) : cJSON_CreateNull()) ||
            !add_output_field(row, "fault", cJSON_CreateBool(state->fault || state->outputs[i].uncertain)) ||
            !add_output_field(row, "pulse_active", cJSON_CreateBool(deadline != 0)) ||
            !add_output_field(row, "pulse_remaining_ms", cJSON_CreateNumber((double)(deadline > now ? deadline - now : 0))))
            goto failed;
    }
    return array;
failed:
    cJSON_Delete(array);return NULL;
}
// Same rows as access_output_array_json, written without a JSON tree (resource plan S2b).
bool access_output_array_write(const access_output_snapshot_t *state,uint64_t now,access_json_callback_t write,void *ctx)
{
    if(!state || state->count>SKAC_MAX_OUTPUTS || !emit(write,ctx,"["))return false;
    for(size_t i=0;i<state->count;i++){
        const uint64_t deadline=state->outputs[i].pulse_deadline_ms;
        const bool known=state->outputs[i].driven && !state->outputs[i].uncertain;
        char row[320];
        const int n=snprintf(row,sizeof(row),",\"gpio\":%d,\"active_low\":%s,\"enabled\":%s,\"logical_on\":%s,\"command_known\":%s,"
            "\"commanded_high\":%s,\"fault\":%s,\"pulse_active\":%s,\"pulse_remaining_ms\":%llu}",
            (int)state->outputs[i].gpio,state->outputs[i].active_low?"true":"false",state->outputs[i].disabled?"false":"true",
            state->outputs[i].active?"true":"false",known?"true":"false",
            !known?"null":state->outputs[i].active!=state->outputs[i].active_low?"true":"false",
            state->fault||state->outputs[i].uncertain?"true":"false",deadline?"true":"false",
            (unsigned long long)(deadline>now?deadline-now:0));
        if(!emit(write,ctx,i?",{\"name\":":"{\"name\":") ||
           !access_json_string(write,ctx,state->outputs[i].name,sizeof(state->outputs[i].name)) ||
           n<=0 || (size_t)n>=sizeof(row) || !write(row,(size_t)n,ctx))return false;
    }
    return emit(write,ctx,"]");
}
cJSON *access_output_snapshot_json(const access_output_snapshot_t *state,uint64_t now)
{
    if(!state)return NULL;
    cJSON *root = cJSON_CreateObject();
    if (!root)
        return NULL;
    if (!add_output_field(root, "outputs", access_output_array_json(state, now)))
        goto failed;
    char boot[17];snprintf(boot,sizeof(boot),"%016llx",(unsigned long long)state->boot_id);
    if (!add_output_field(root, "boot_id", cJSON_CreateString(boot)) ||
        !add_output_field(root, "revision", cJSON_CreateNumber(state->revision)) ||
        !add_output_field(root, "uptime_ms", cJSON_CreateNumber((double)now)) ||
        !add_output_field(root, "armed", cJSON_CreateBool(state->armed)) ||
        !add_output_field(root, "fault", cJSON_CreateBool(state->fault)) ||
        !add_output_field(root, "updating", cJSON_CreateBool(state->updating)))
        goto failed;
    return root;
failed:
    cJSON_Delete(root);
    return NULL;
}
// Views and backups stream in fixed windows (resource plan S2a). Each pass
// takes the settings lock, re-serializes the stable profile, skips the bytes
// already sent and captures the next window; the lock is released before I/O.
// Every pass must see the first pass's revision, otherwise the response stops
// and the client retries. Peak heap is one window instead of the whole profile.
// ponytail: O(N^2/W) formatting per response; a resumable serializer removes the
// repetition if read CPU ever matters (reads are rare after S1a).
#define VIEW_WINDOW 2048u
typedef struct {
    char *data;size_t skip,used;uint32_t revision,consumed;bool started,full,changed;
} view_window_t;
static bool window_append(view_window_t *w,const void *data,size_t size)
{
    const char *bytes=data;
    const size_t skipped=size<w->skip?size:w->skip;
    w->skip-=skipped;bytes+=skipped;size-=skipped;
    const size_t room=VIEW_WINDOW-w->used,n=size<room?size:room;
    memcpy(w->data+w->used,bytes,n);w->used+=n;
    if(n<size){w->full=true;return false;}
    return true;
}
// Returns false only on failure; *more reports that another window follows.
static bool window_pass(view_window_t *w,size_t sent,bool (*reader)(const access_settings_t *,void *),void *context,bool *more)
{
    w->skip=sent;w->used=0;w->full=false;
    const bool completed=access_manager_read(reader,context);
    if(w->changed || (!completed && !w->full))return false;
    *more=w->full;return true;
}
// A single-use consumption changes a credential without a new revision, so
// every window must also see the same consumption counter.
static bool window_revision(view_window_t *w,const access_settings_t *s)
{
    const uint32_t consumed=access_manager_consumed_locked();
    if(!w->started){w->started=true;w->revision=s->revision;w->consumed=consumed;}
    else if(s->revision!=w->revision || consumed!=w->consumed){w->changed=true;return false;}
    return true;
}
typedef struct {uint64_t id;uint32_t generation;} view_device_t;
typedef struct {
    view_window_t window;
    access_board_t board;int8_t led_gpio,button_gpio;size_t device_count;
    bool config_only;
    view_device_t devices[SKAC_MAX_KEYPADS];
} view_capture_t;
static bool capture_chunk(const char *data,size_t size,void *context)
{ return window_append(&((view_capture_t *)context)->window,data,size); }
static bool capture_settings(const access_settings_t *s,void *context)
{
    view_capture_t *c=context;
    if(s->device_count>SKAC_MAX_KEYPADS || !window_revision(&c->window,s))return false;
    c->board=s->board;c->led_gpio=s->hardware.led_gpio;c->button_gpio=s->hardware.button_gpio;c->device_count=s->device_count;
    for(size_t i=0;i<s->device_count;i++){c->devices[i].id=s->devices[i].id;c->devices[i].generation=s->devices[i].generation;}
    return access_json_write(s,capture_chunk,c,c->config_only);
}
static bool capture_backup_chunk(void *context,const uint8_t *data,size_t size)
{ return window_append(context,data,size); }
static bool capture_backup(const access_settings_t *s,void *context)
{ size_t size=0;return window_revision(context,s)&&access_persist_export_stream(s,capture_backup_chunk,context,&size); }
bool access_view_backup_write(access_persist_write_fn write,void *ctx,size_t *written)
{
    if(!write || !written)return false;
    *written=0;
    view_window_t window={.data=malloc(VIEW_WINDOW)};
    if(!window.data)return false;
    size_t sent=0;bool ok=true,more=true;
    while(ok&&more){
        ok=window_pass(&window,sent,capture_backup,&window,&more);
        if(ok&&window.used)ok=write(ctx,(const uint8_t *)window.data,window.used);
        sent+=window.used;
    }
    free(window.data);
    if(ok)*written=sent;
    return ok;
}
typedef struct {
    uint32_t id, revision;
    bool current, found, http, enabled;
    uint8_t escape_mode;
    access_action_info_t info;
} action_details_capture_t;
static bool capture_action_details(const access_settings_t *s, void *context)
{
    action_details_capture_t *capture=context;
    capture->current=s->revision==capture->revision;
    if(!capture->current)return true;
    for(size_t i=0;i<s->core.policy.action_count;i++){
        const skac_action_t *action=&s->core.policy.actions[i];
        if(action->id!=capture->id)continue;
        capture->found=true;
        capture->http=action->kind==SKAC_ACTION_HTTP;
        if(!capture->http)return true;
        capture->enabled=!action->disabled;
        capture->escape_mode=action->escape_mode;
        capture->info=s->actions[i];
        access_http_retain(&capture->info);
        return true;
    }
    return true;
}
skac_result_t access_view_action_details(uint32_t id,uint32_t revision,cJSON **details,const char **error)
{
    if(details)*details=NULL;
    if(error)*error="HTTP action details are unavailable";
    if(!id||!revision||!details||!error)return SKAC_INVALID;
    action_details_capture_t capture={.id=id,.revision=revision};
    if(!access_manager_read(capture_action_details,&capture))return SKAC_PROVIDER_ERROR;
    if(!capture.current){
        *error="Configuration revision changed; reload actions and try again";
        return SKAC_CONFLICT;
    }
    if(!capture.found){*error="Action was not found at this configuration revision";return SKAC_NOT_FOUND;}
    if(!capture.http){*error="Selected action is not an HTTP action";return SKAC_INVALID;}
    const char *url=NULL,*headers=NULL,*body=NULL;
    access_http_unpack(&capture.info,&url,&headers,&body);
    access_http_bearer_t bearer={0};
    if(!access_http_split_bearer(headers,&bearer)){
        access_http_release(&capture.info);
        *error="The saved request has ambiguous Authorization headers. Replace the action to edit its private fields.";
        return SKAC_CONFLICT;
    }
    char *filtered_headers=NULL;const char *custom_headers=headers;
    if(bearer.line){
        size_t prefix=(size_t)(bearer.line-headers);
        const char *suffix=bearer.line+bearer.length;
        if(*suffix=='\n')suffix++;
        if(!*suffix&&prefix)prefix--; // remove the separator before a final line
        const size_t suffix_size=strlen(suffix);
        filtered_headers=malloc(prefix+suffix_size+1);
        if(!filtered_headers){access_http_release(&capture.info);*error="Not enough memory to read HTTP action details";return SKAC_CAPACITY;}
        memcpy(filtered_headers,headers,prefix);
        memcpy(filtered_headers+prefix,suffix,suffix_size);
        filtered_headers[prefix+suffix_size]=0;custom_headers=filtered_headers;
    }
    cJSON *root=cJSON_CreateObject();
    const bool ok=root&&
        cJSON_AddNumberToObject(root,"id",capture.id)&&
        cJSON_AddNumberToObject(root,"revision",capture.revision)&&
        cJSON_AddStringToObject(root,"name",capture.info.name)&&
        cJSON_AddBoolToObject(root,"enabled",capture.enabled)&&
        cJSON_AddStringToObject(root,"escape_mode",capture.escape_mode==SKAC_ESCAPE_JSON?"json":"text")&&
        cJSON_AddStringToObject(root,"method",access_http_method(&capture.info))&&
        cJSON_AddNumberToObject(root,"timeout_ms",capture.info.http.timeout_ms)&&
        cJSON_AddStringToObject(root,"url",url)&&
        cJSON_AddStringToObject(root,"headers",custom_headers)&&
        cJSON_AddStringToObject(root,"body",body)&&
        cJSON_AddStringToObject(root,"auth_mode",bearer.line?"bearer":"none")&&
        cJSON_AddBoolToObject(root,"token_configured",bearer.line!=NULL);
    free(filtered_headers);access_http_release(&capture.info);
    if(!ok){cJSON_Delete(root);*error="Not enough memory to build HTTP action details";return SKAC_CAPACITY;}
    *details=root;return SKAC_OK;
}
// Emits "observations":[...],"status":{...}. Observations are filtered to the
// associations and generations captured with the caller's snapshot.
static bool write_live(access_json_callback_t write,void *ctx,const view_device_t *devices,size_t device_count)
{
    bool ok=emit(write,ctx,"\"observations\":[");
    access_observed_t observed;bool comma=false;
    for(size_t i=0;ok&&i<SKAC_MAX_CREDENTIALS&&access_manager_observed_at(i,&observed);i++){
        bool bound=false;for(size_t d=0;d<device_count;d++)if(devices[d].id==observed.keypad&&devices[d].generation==observed.generation)bound=true;
        if(!bound)continue;
        char mac[18],row[384];access_device_text(observed.keypad,mac);
        const char *method=observed.method==1?"PIN":observed.method==2?"NFC":observed.method==3?"Fingerprint":"Lock";
        const int size=snprintf(row,sizeof(row),"%s{\"keypad\":\"%s\",\"generation\":%lu,\"method\":\"%s\",\"reference\":%lu,\"last_event\":%.0f,\"last_seen_ms\":%.0f,\"action_failed\":%s}",comma?",":"",mac,(unsigned long)observed.generation,method,(unsigned long)observed.reference,(double)observed.sequence,(double)observed.seen,observed.failed?"true":"false");
        ok=size>0&&(size_t)size<sizeof(row)&&write(row,(size_t)size,ctx);comma=true;
    }
    return ok&&emit(write,ctx,"],\"status\":")&&access_manager_status_write(write,ctx);
}
typedef struct {size_t count;view_device_t devices[SKAC_MAX_KEYPADS];} live_capture_t;
static bool capture_devices(const access_settings_t *s,void *context)
{
    live_capture_t *c=context;
    if(s->device_count>SKAC_MAX_KEYPADS)return false;
    c->count=s->device_count;
    for(size_t i=0;i<s->device_count;i++){c->devices[i].id=s->devices[i].id;c->devices[i].generation=s->devices[i].generation;}
    return true;
}
bool access_view_live_write(access_json_callback_t write,void *ctx)
{
    live_capture_t devices={0};
    return access_manager_read(capture_devices,&devices)&&emit(write,ctx,"{")&&
           write_live(write,ctx,devices.devices,devices.count)&&emit(write,ctx,"}");
}
bool access_view_write(access_json_callback_t write,void *ctx,bool config_only)
{
    view_capture_t *snapshot=calloc(1,sizeof(*snapshot));
    if(!snapshot)return false;
    snapshot->config_only=config_only;
    snapshot->window.data=malloc(VIEW_WINDOW);
    if(!snapshot->window.data){free(snapshot);return false;}
    size_t sent=0;bool ok=true,more=true;
    while(ok&&more){
        ok=window_pass(&snapshot->window,sent,capture_settings,snapshot,&more);
        if(ok&&!sent&&!config_only)ok=emit(write,ctx,"{\"config\":");
        if(ok&&snapshot->window.used)ok=write(snapshot->window.data,snapshot->window.used,ctx);
        sent+=snapshot->window.used;
    }
    free(snapshot->window.data);snapshot->window.data=NULL;
    if(ok&&!config_only){
        // The editor token read with the configuration above (the status below
        // is a later read and may already be newer).
        char consumed[32];snprintf(consumed,sizeof(consumed),",\"consumed\":%lu",(unsigned long)snapshot->window.consumed);
        ok=emit(write,ctx,consumed)&&emit(write,ctx,",")&&write_live(write,ctx,snapshot->devices,snapshot->device_count);
        bool comma=false;
        if(ok)ok=emit(write,ctx,",\"available_gpio\":[");
        skac_hardware_policy_t policy=skac_hardware_native_policy(snapshot->board.gpio,snapshot->board.reserved_gpio,snapshot->board.configured);
        comma=false;
        // Every declared pin remains visible. Only the template's reserved pins
        // and its assigned roles are removed from relay choices, not a board blacklist.
        uint64_t candidates=snapshot->board.gpio & ~snapshot->board.reserved_gpio;
        if(snapshot->led_gpio>=0)candidates&=~(UINT64_C(1)<<snapshot->led_gpio);
        if(snapshot->button_gpio>=0)candidates&=~(UINT64_C(1)<<snapshot->button_gpio);
        for(unsigned pin=0;ok&&pin<64;pin++)if(candidates&(UINT64_C(1)<<pin)){
            char number[8];snprintf(number,sizeof(number),"%s%u",comma?",":"",pin);ok=emit(write,ctx,number);comma=true;
        }
        if(ok)ok=emit(write,ctx,"],\"gpio_unavailable\":[");
        comma=false;
        for(unsigned pin=0;ok&&pin<64;pin++)if(candidates&(UINT64_C(1)<<pin)){
            const uint64_t bit=UINT64_C(1)<<pin;
            const char *reason=!(policy.valid_gpio_mask&bit)?"Not present on this chip":
                (policy.platform_reserved_mask&bit)?"In use by flash, PSRAM or an active peripheral":
                !(policy.output_gpio_mask&bit)?"Input-only GPIO":NULL;
            if(reason){char row[160];snprintf(row,sizeof(row),"%s{\"gpio\":%u,\"reason\":\"%s\"}",comma?",":"",pin,reason);ok=emit(write,ctx,row);comma=true;}
        }
        if(ok)ok=emit(write,ctx,"]}");
    }
    free(snapshot);return ok;
}
