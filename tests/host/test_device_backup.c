// SPDX-License-Identifier: GPL-3.0-only
// Synthetic settings only. No device configuration, backup file or secrets are read.
#include "device_backup.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "access_manager.h"
#include "auth_manager.h"
#include "mqtt_manager.h"
#include "touch_manager.h"
#include "wifi_manager.h"

static skac_target_t live_target=SKAC_TARGET_ESP32C3;
bool access_manager_read(bool (*reader)(const access_settings_t *,void *),void *context){static access_settings_t live;memset(&live,0,sizeof(live));live.hardware.target=live_target;live.revision=7;return reader(&live,context);}
static unsigned access_edits, wifi_imports, auth_imports;
static cJSON *last_command;

cJSON *access_manager_config_export(void)
{
    cJSON *o = cJSON_CreateObject();
    assert(o && cJSON_AddNumberToObject(o, "schema", 3) &&
           cJSON_AddNumberToObject(o, "revision", 7) &&
           cJSON_AddStringToObject(o, "target", skac_target_name(live_target)));
    return o;
}
esp_err_t access_manager_edit(const cJSON *command, const char **error)
{
    (void)error;
    ++access_edits;
    last_command = cJSON_Duplicate(command, true);
    return ESP_OK;
}
bool wifi_backup_export(cJSON *root)
{
    cJSON *wifi = cJSON_CreateObject(), *ap = cJSON_CreateObject();
    assert(wifi && ap && cJSON_AddStringToObject(wifi, "ssid", "fixture-net") &&
           cJSON_AddStringToObject(wifi, "ntp_server", "time.fixture.test") &&
           cJSON_AddBoolToObject(wifi, "password_set", true) &&
           cJSON_AddStringToObject(ap, "ssid", "fixture-ap") &&
           cJSON_AddBoolToObject(ap, "password_set", true));
    assert(cJSON_AddItemToObject(root, "wifi", wifi) && cJSON_AddItemToObject(root, "ap", ap));
    return true;
}
esp_err_t wifi_backup_import(const cJSON *root)
{
    (void)root;
    ++wifi_imports;
    return ESP_OK;
}
cJSON *mqtt_config_export(mqtt_export_view_t view)
{
    assert(view == MQTT_EXPORT_VIEW_FE);
    cJSON *o = cJSON_CreateObject();
    assert(o && cJSON_AddStringToObject(o, "host", "broker.example") &&
           cJSON_AddBoolToObject(o, "password_set", true));
    return o;
}
cJSON *auth_manager_config_export(void)
{
    cJSON *o = cJSON_CreateObject();
    assert(o && cJSON_AddBoolToObject(o, "enabled", true) &&
           cJSON_AddStringToObject(o, "username", "admin") &&
           cJSON_AddBoolToObject(o, "password_set", true));
    return o;
}
esp_err_t auth_manager_backup_import(const cJSON *root, const char **error)
{
    (void)root;
    (void)error;
    ++auth_imports;
    return ESP_OK;
}
cJSON *touch_manager_export_backup(void)
{
    cJSON *o = cJSON_CreateObject(), *keypads = cJSON_CreateArray(), *item = cJSON_CreateObject();
    assert(o && keypads && item && cJSON_AddBoolToObject(o, "paired", true) &&
           cJSON_AddStringToObject(o, "paired_name", "Fixture keypad") &&
           cJSON_AddStringToObject(item, "id", "C0:00:00:00:00:01") &&
           cJSON_AddStringToObject(item, "address", "C0:00:00:00:00:01") &&
           cJSON_AddStringToObject(item, "name", "Fixture keypad") &&
           cJSON_AddStringToObject(item, "model", "SwitchBot Keypad Touch") &&
           cJSON_AddNumberToObject(item, "generation", 4) &&
           cJSON_AddItemToArray(keypads, item) && cJSON_AddItemToObject(o, "keypads", keypads));
    return o;
}

static cJSON *make_backup(void)
{
    cJSON *backup = device_backup_export();
    assert(backup);
    return backup;
}

int main(void)
{
    cJSON *backup = make_backup();
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(backup, "complete")));
    assert(strstr(cJSON_GetObjectItemCaseSensitive(backup, "description")->valuestring,
                  "Not a complete device clone"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(backup, "layout")->valuestring, "4m-dev-v2"));
    cJSON *sections = cJSON_GetObjectItemCaseSensitive(backup, "sections");
    assert(cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(sections, "access")));
    const cJSON *network = cJSON_GetObjectItemCaseSensitive(sections, "network");
    const cJSON *wifi = cJSON_GetObjectItemCaseSensitive(network, "wifi");
    const cJSON *ntp = cJSON_GetObjectItemCaseSensitive(wifi, "ntp_server");
    assert(cJSON_IsString(ntp) && !strcmp(ntp->valuestring, "time.fixture.test"));
    cJSON *touch = cJSON_GetObjectItemCaseSensitive(sections, "touch");
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(touch, "keypads")) == 1);
    assert(cJSON_GetArraySize(touch) == 3);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(touch, "paired")));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(touch, "paired_name")->valuestring,
                   "Fixture keypad"));
    char *wire = cJSON_PrintUnformatted(backup);
    assert(wire && !strstr(wire, "\"password\":"));
    cJSON_free(wire);

    const char *error = NULL;
    assert(device_backup_restore(backup, &error) == ESP_ERR_INVALID_ARG && access_edits == 0);
    assert(cJSON_AddStringToObject(backup,"restore_scope","access"));
    assert(device_backup_restore(backup, &error) == ESP_OK && error == NULL);
    assert(access_edits == 1 && wifi_imports == 0 && auth_imports == 0);
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(last_command, "op")->valuestring, "restore"));
    assert(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(last_command, "revision")) == 7);
    cJSON_Delete(last_command);
    last_command = NULL;

    cJSON *bad = cJSON_Duplicate(backup, true);
    cJSON_ReplaceItemInObjectCaseSensitive(bad, "layout", cJSON_CreateString("other-layout"));
    assert(device_backup_restore(bad, &error) == ESP_ERR_INVALID_ARG && access_edits == 1);
    cJSON_Delete(bad);
    bad = cJSON_Duplicate(backup, true);
    cJSON_ReplaceItemInObjectCaseSensitive(bad, "target", cJSON_CreateString("esp32"));
    assert(device_backup_restore(bad, &error) == ESP_ERR_INVALID_ARG && access_edits == 1);
    cJSON_Delete(bad);
    bad = cJSON_Duplicate(backup, true);
    cJSON_ReplaceItemInObjectCaseSensitive(bad, "schema", cJSON_CreateNumber(99));
    assert(device_backup_restore(bad, &error) == ESP_ERR_INVALID_ARG && access_edits == 1);
    cJSON_Delete(bad);
    bad = cJSON_Duplicate(backup, true);
    cJSON_DeleteItemFromObjectCaseSensitive(bad, "restore_scopes");
    assert(device_backup_restore(bad, &error) == ESP_ERR_INVALID_ARG && access_edits == 1);
    cJSON_Delete(bad);
    assert(wifi_imports == 0 && auth_imports == 0);
    cJSON *scopes=cJSON_GetObjectItemCaseSensitive(backup,"restore_scopes");
    assert(cJSON_GetArraySize(scopes)==5);
    assert(!strcmp(cJSON_GetArrayItem(scopes,1)->valuestring,"wifi"));
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(backup,"reference_only_scopes"))==1);
    cJSON *legacy=cJSON_Duplicate(backup,true);assert(legacy);
    cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(legacy,"schema"),1);
    cJSON_ReplaceItemInObjectCaseSensitive(legacy,"restore_scopes",cJSON_Parse("[\"access\"]"));
    cJSON_ReplaceItemInObjectCaseSensitive(legacy,"reference_only_scopes",cJSON_Parse("[\"network\",\"mqtt\",\"auth\",\"touch\"]"));
    // Schema 1 files are refused (ADR-042: one format).
    assert(device_backup_restore(legacy,&error)==ESP_ERR_INVALID_ARG);cJSON_Delete(legacy);
    cJSON_Delete(backup);
    live_target=SKAC_TARGET_ESP32S3;
    backup=make_backup();
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(backup,"target")->valuestring,"esp32s3"));
    sections=cJSON_GetObjectItemCaseSensitive(backup,"sections");
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(sections,"access"),"target")->valuestring,"esp32s3"));
    assert(cJSON_AddStringToObject(backup,"restore_scope","access"));
    assert(device_backup_restore(backup,&error)==ESP_OK);
    cJSON_Delete(last_command);last_command=NULL;
    live_target=SKAC_TARGET_ESP32C3;
    assert(device_backup_restore(backup,&error)==ESP_ERR_INVALID_ARG);
    assert(access_edits==2);
    cJSON_Delete(backup);
    puts("PASS reviewed-scope envelope, explicit access selection and legacy compatibility");
    return 0;
}
