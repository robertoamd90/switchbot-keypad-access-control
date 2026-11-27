// SPDX-License-Identifier: GPL-3.0-only
#include "skac_store_nvs.h"
#include "skac_store.h"
#include "nvs.h"

static skac_result_t read_key(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *n)
{
    (void)ctx;
    nvs_handle_t handle;
    esp_err_t err = nvs_open_from_partition("config", "skac", NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return SKAC_NOT_FOUND;
    if (err != ESP_OK) return SKAC_STORAGE_ERROR;
    *n = cap;
    err = nvs_get_blob(handle, key, out, n);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return SKAC_NOT_FOUND;
    if (err == ESP_ERR_NVS_INVALID_LENGTH) return SKAC_CORRUPT;
    return err == ESP_OK ? SKAC_OK : SKAC_STORAGE_ERROR;
}
static skac_result_t write_key(void *ctx, const char *key, const uint8_t *data, size_t n)
{
    (void)ctx;
    nvs_handle_t handle;
    esp_err_t err = nvs_open_from_partition("config", "skac", NVS_READWRITE, &handle);
    if (err != ESP_OK) return SKAC_STORAGE_ERROR;
    err = nvs_set_blob(handle, key, data, n);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_OK ? SKAC_OK : SKAC_STORAGE_ERROR;
}
static const skac_store_io_t io = {.context = NULL, .read = read_key, .write = write_key};
skac_result_t skac_store_nvs_load(skac_target_t target, skac_config_t *out)
{
    return skac_store_load(&io, target, out);
}
skac_result_t skac_store_nvs_save(const skac_config_t *candidate, uint64_t expected_generation)
{
    return skac_store_save(&io, candidate, expected_generation);
}
