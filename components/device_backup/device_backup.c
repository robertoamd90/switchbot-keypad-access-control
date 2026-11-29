// SPDX-License-Identifier: GPL-3.0-only
#include "device_backup.h"
#include <string.h>
#include "access_manager.h"
#include "auth_manager.h"
#include "mqtt_manager.h"
#include "touch_manager.h"
#include "wifi_manager.h"

#define DEVICE_BACKUP_FORMAT "skac-device-settings"
#define DEVICE_BACKUP_SCHEMA 2
// Keep aligned with PROJECT_VER and the OTA image compatibility check.
#define DEVICE_BACKUP_LAYOUT "4m-dev-v2"

static const cJSON *member(const cJSON *object, const char *name)
{
    return cJSON_GetObjectItemCaseSensitive(object, name);
}

static bool add_touch_metadata(cJSON *sections)
{
    cJSON *source = touch_manager_export();
    cJSON *touch = cJSON_CreateObject();
    if (!source || !touch) {
        cJSON_Delete(source);
        cJSON_Delete(touch);
        return false;
    }
    const cJSON *keypads = member(source, "keypads");
    cJSON *items = cJSON_CreateArray();
    bool ok = items && cJSON_AddBoolToObject(touch, "paired", cJSON_IsTrue(member(source, "paired"))) &&
              cJSON_AddStringToObject(touch, "paired_name",
                                      cJSON_IsString(member(source, "paired_name"))
                                          ? member(source, "paired_name")->valuestring
                                          : "Keypad Touch") &&
              cJSON_AddItemToObject(touch, "keypads", items);
    if (!ok) {
        if (items && !member(touch, "keypads"))
            cJSON_Delete(items);
        cJSON_Delete(source);
        cJSON_Delete(touch);
        return false;
    }
    const cJSON *entry;
    cJSON_ArrayForEach(entry, keypads) {
        const cJSON *id = member(entry, "id"), *address = member(entry, "address"),
                    *name = member(entry, "name"), *model = member(entry, "model"),
                    *generation = member(entry, "generation");
        if (!cJSON_IsString(id) || !cJSON_IsString(address) || !cJSON_IsString(name) ||
            !cJSON_IsString(model) || !cJSON_IsNumber(generation))
            continue;
        cJSON *item = cJSON_CreateObject();
        if (!item || !cJSON_AddStringToObject(item, "id", id->valuestring) ||
            !cJSON_AddStringToObject(item, "address", address->valuestring) ||
            !cJSON_AddStringToObject(item, "name", name->valuestring) ||
            !cJSON_AddStringToObject(item, "model", model->valuestring) ||
            !cJSON_AddNumberToObject(item, "generation", generation->valuedouble) ||
            !cJSON_AddItemToArray(items, item)) {
            cJSON_Delete(item);
            cJSON_Delete(source);
            cJSON_Delete(touch);
            return false;
        }
    }
    cJSON_Delete(source);
    if (!cJSON_AddItemToObject(sections, "touch", touch)) {
        cJSON_Delete(touch);
        return false;
    }
    return true;
}

typedef struct { skac_target_t target; uint32_t revision; } access_identity_t;
static bool read_identity(const access_settings_t *settings, void *context)
{
    access_identity_t *identity = context;
    identity->target = settings->hardware.target;
    identity->revision = settings->revision;
    return true;
}
static cJSON *backup_access_metadata(void)
{
    access_identity_t identity;
    if (!access_manager_read(read_identity, &identity))
        return NULL;
    cJSON *metadata = cJSON_CreateObject();
    if (metadata && !cJSON_AddStringToObject(metadata, "target",
                                             identity.target == SKAC_TARGET_ESP32C3 ? "esp32c3" : "esp32")) {
        cJSON_Delete(metadata);
        return NULL;
    }
    return metadata;
}
static cJSON *export_settings(bool reference_only)
{
    cJSON *access = reference_only?backup_access_metadata():access_manager_config_export();
    cJSON *root = cJSON_CreateObject();
    cJSON *sections = cJSON_CreateObject();
    cJSON *network = cJSON_CreateObject();
    cJSON *mqtt = mqtt_config_export(MQTT_EXPORT_VIEW_FE);
    cJSON *auth = auth_manager_config_export();
    if (!access || !root || !sections || !network || !mqtt || !auth) {
        cJSON_Delete(access);
        cJSON_Delete(root);
        cJSON_Delete(sections);
        cJSON_Delete(network);
        cJSON_Delete(mqtt);
        cJSON_Delete(auth);
        return NULL;
    }
    const cJSON *target = member(access, "target");
    if (!cJSON_IsString(target) || !wifi_backup_export(network) ||
        !cJSON_AddBoolToObject(root, "complete", false) ||
        !cJSON_AddStringToObject(root, "format", DEVICE_BACKUP_FORMAT) ||
        !cJSON_AddStringToObject(root, "description",
                                 "Not a complete device clone. Restore access directly and review Wi-Fi, AP, MQTT and administrator settings in their normal forms. Re-enter excluded passwords; keypad pairing material is not included.") ||
        !cJSON_AddNumberToObject(root, "schema", DEVICE_BACKUP_SCHEMA) ||
        !cJSON_AddStringToObject(root, "layout", DEVICE_BACKUP_LAYOUT) ||
        !cJSON_AddStringToObject(root, "target", target->valuestring))
        goto failed;

    cJSON *restore_scopes = cJSON_AddArrayToObject(root, "restore_scopes");
    cJSON *reference_scopes = cJSON_AddArrayToObject(root, "reference_only_scopes");
    if (!restore_scopes || !reference_scopes ||
        !cJSON_AddItemToArray(restore_scopes, cJSON_CreateString("access")) ||
        !cJSON_AddItemToArray(restore_scopes, cJSON_CreateString("wifi")) ||
        !cJSON_AddItemToArray(restore_scopes, cJSON_CreateString("ap")) ||
        !cJSON_AddItemToArray(restore_scopes, cJSON_CreateString("mqtt")) ||
        !cJSON_AddItemToArray(restore_scopes, cJSON_CreateString("auth")) ||
        !cJSON_AddItemToArray(reference_scopes, cJSON_CreateString("touch")) ||
        !cJSON_AddItemToObject(sections, "access", access))
        goto failed;
    access = NULL;
    if (!cJSON_AddItemToObject(sections, "network", network))
        goto failed;
    network = NULL;
    if (!cJSON_AddItemToObject(sections, "mqtt", mqtt))
        goto failed;
    mqtt = NULL;
    if (!cJSON_AddItemToObject(sections, "auth", auth))
        goto failed;
    auth = NULL;
    if (!add_touch_metadata(sections) || !cJSON_AddItemToObject(root, "sections", sections))
        goto failed;
    return root;

failed:
    cJSON_Delete(access);
    cJSON_Delete(network);
    cJSON_Delete(mqtt);
    cJSON_Delete(auth);
    cJSON_Delete(sections);
    cJSON_Delete(root);
    return NULL;
}

cJSON *device_backup_export(void){return export_settings(false);}
cJSON *device_backup_export_references(void){cJSON *o=export_settings(true);if(o&&!cJSON_AddBoolToObject(o,"access_embedded",false)){cJSON_Delete(o);return NULL;}return o;}

static bool is_scope_list(const cJSON *array, const char *const *expected, size_t count)
{
    if (!cJSON_IsArray(array) || (size_t)cJSON_GetArraySize(array) != count)
        return false;
    for (size_t i = 0; i < count; ++i) {
        const cJSON *item = cJSON_GetArrayItem(array, (int)i);
        if (!cJSON_IsString(item) || strcmp(item->valuestring, expected[i]))
            return false;
    }
    return true;
}

esp_err_t device_backup_restore(const cJSON *backup, const char **error)
{
    static const char *const old_restorable[] = {"access"};
    static const char *const old_references[] = {"network", "mqtt", "auth", "touch"};
    static const char *const restorable[] = {"access", "wifi", "ap", "mqtt", "auth"};
    static const char *const references[] = {"touch"};
    if (!error)
        return ESP_ERR_INVALID_ARG;
    *error = NULL;
    if (!cJSON_IsObject(backup)) {
        *error = "Invalid device settings file";
        return ESP_ERR_INVALID_ARG;
    }
    const cJSON *format = member(backup, "format"), *schema = member(backup, "schema"),
                *layout = member(backup, "layout"), *target = member(backup, "target"),
                *sections = member(backup, "sections");
    if (!cJSON_IsString(format) || strcmp(format->valuestring, DEVICE_BACKUP_FORMAT) ||
        !cJSON_IsNumber(schema) || (schema->valuedouble != 1 && schema->valuedouble != DEVICE_BACKUP_SCHEMA) ||
        !cJSON_IsBool(member(backup, "complete")) || cJSON_IsTrue(member(backup, "complete")) ||
        !cJSON_IsString(layout) || strcmp(layout->valuestring, DEVICE_BACKUP_LAYOUT) ||
        !cJSON_IsString(target) ||
        !(schema->valuedouble == 1 ?
            (is_scope_list(member(backup, "restore_scopes"), old_restorable, 1) &&
             is_scope_list(member(backup, "reference_only_scopes"), old_references, 4)) :
            (is_scope_list(member(backup, "restore_scopes"), restorable, 5) &&
             is_scope_list(member(backup, "reference_only_scopes"), references, 1) &&
             cJSON_IsString(member(backup, "restore_scope")) &&
             !strcmp(member(backup, "restore_scope")->valuestring, "access"))) ||
        !cJSON_IsObject(sections) || !cJSON_IsObject(member(sections, "access"))) {
        *error = "Unsupported, incomplete or malformed device settings file";
        return ESP_ERR_INVALID_ARG;
    }
    if (strcmp(target->valuestring, "esp32") && strcmp(target->valuestring, "esp32c3")) {
        *error = "Device settings file has an unsupported chip target";
        return ESP_ERR_INVALID_ARG;
    }
    access_identity_t identity = {.target = SKAC_TARGET_ESP32};
    const bool loaded = access_manager_read(read_identity, &identity);
    const skac_target_t current_target = identity.target;
    const uint32_t revision = loaded ? identity.revision : 0;
    if (!loaded) {
        *error = "Current access configuration is unavailable";
        return ESP_ERR_INVALID_STATE;
    }
    const cJSON *snapshot = member(sections, "access"), *snapshot_target = member(snapshot, "target");
    const char *target_name = current_target == SKAC_TARGET_ESP32C3 ? "esp32c3" : "esp32";
    if (strcmp(target_name, target->valuestring) || !cJSON_IsString(snapshot_target) ||
        strcmp(snapshot_target->valuestring, target->valuestring)) {
        *error = "Device settings file targets a different chip";
        return ESP_ERR_INVALID_ARG;
    }
    if (!revision || revision >= UINT32_MAX) {
        *error = "Current access configuration revision is invalid";
        return ESP_ERR_INVALID_STATE;
    }
    cJSON *command = cJSON_CreateObject();
    cJSON *snapshot_copy = cJSON_Duplicate(snapshot, true);
    const bool command_ready = command && snapshot_copy &&
        cJSON_AddStringToObject(command, "op", "restore") &&
        cJSON_AddNumberToObject(command, "revision", revision) &&
        cJSON_AddItemToObject(command, "snapshot", snapshot_copy);
    if (!command_ready) {
        cJSON_Delete(snapshot_copy);
        cJSON_Delete(command);
        *error = "Could not prepare access configuration restore";
        return ESP_ERR_NO_MEM;
    }
    const esp_err_t result = access_manager_edit(command, error);
    cJSON_Delete(command);
    if (result == ESP_OK)
        *error = NULL;
    else if (!*error)
        *error = "Access configuration restore failed";
    return result;
}
