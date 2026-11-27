// SPDX-License-Identifier: GPL-3.0-only
#include "skac_owner_nvs.h"
#include "esp_flash_encrypt.h"
#include "esp_partition.h"
#include "nvs.h"
#include "nvs_flash.h"

static bool ready;
static skac_result_t protection(void *context)
{
    (void)context;
    return ready && esp_flash_encryption_enabled() ? SKAC_OK : SKAC_UNSUPPORTED;
}
skac_result_t skac_owner_nvs_init(void)
{
    if (ready) return protection(NULL);
    if (!esp_flash_encryption_enabled()) return SKAC_UNSUPPORTED;
    const esp_partition_t *keys = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, "nvs_keys");
    const esp_partition_t *data = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_NVS, "secrets");
    if (!keys || !keys->encrypted || keys->size != 4096 || !data || data->encrypted ||
        data->size < 12288) return SKAC_UNSUPPORTED;
    // SDK secure-init returns OK for an already-open plain partition. Exclusively
    // close it first at startup so that OK must refer to this secure open.
    esp_err_t err = nvs_flash_deinit_partition("secrets");
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_INITIALIZED) return SKAC_STORAGE_ERROR;
    nvs_sec_cfg_t cfg = {0};
    err = nvs_flash_read_security_cfg(keys, &cfg);
    if (err == ESP_OK) err = nvs_flash_secure_init_partition("secrets", &cfg);
    skac_crypto_zero(&cfg, sizeof(cfg));
    ready = err == ESP_OK;
    return ready ? SKAC_OK : SKAC_STORAGE_ERROR;
}
static skac_result_t read_owner(void *context, uint8_t *out, size_t capacity, size_t *n)
{
    if (protection(context) != SKAC_OK) return SKAC_UNSUPPORTED;
    nvs_handle_t handle;
    esp_err_t err = nvs_open_from_partition("secrets", "owner", NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return SKAC_NOT_FOUND;
    if (err != ESP_OK) return SKAC_STORAGE_ERROR;
    *n = capacity;
    err = nvs_get_blob(handle, "record", out, n);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return SKAC_NOT_FOUND;
    if (err == ESP_ERR_NVS_INVALID_LENGTH) return SKAC_CORRUPT;
    return err == ESP_OK ? SKAC_OK : SKAC_STORAGE_ERROR;
}
static skac_result_t write_owner(void *context, const uint8_t *data, size_t n)
{
    if (protection(context) != SKAC_OK) return SKAC_UNSUPPORTED;
    nvs_handle_t handle;
    esp_err_t err = nvs_open_from_partition("secrets", "owner", NVS_READWRITE, &handle);
    if (err != ESP_OK) return SKAC_STORAGE_ERROR;
    err = nvs_set_blob(handle, "record", data, n);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_OK ? SKAC_OK : SKAC_STORAGE_ERROR;
}
static const skac_owner_io_t io = {
    .protection = protection, .read = read_owner, .write = write_owner
};
skac_result_t skac_owner_nvs_load(skac_owner_snapshot_t *out)
{
    return skac_owner_load(&io, out);
}
skac_result_t skac_owner_nvs_save(const skac_auth_record_t *record, uint64_t expected)
{
    return skac_owner_save(&io, record, expected);
}
