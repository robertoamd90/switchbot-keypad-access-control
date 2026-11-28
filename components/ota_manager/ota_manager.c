// SPDX-License-Identifier: GPL-3.0-only
// BBB bf5822b2f4822e2722da7d9a2818482e5dfdd87b manual upload subset.
// Attribution and modifications: THIRD_PARTY_NOTICES.md.
#include "ota_manager.h"
#include "esp_ota_ops.h"
#include <stdlib.h>
struct ota_upload_session {
    const esp_partition_t *partition;
    esp_ota_handle_t ota;
};
esp_err_t ota_manager_upload_begin(size_t image_size, ota_upload_session_t **out_session)
{
    if (!out_session)
        return ESP_ERR_INVALID_ARG;
    *out_session = NULL;
    if (image_size == 0)
        return ESP_ERR_INVALID_SIZE;

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part)
        return ESP_ERR_NOT_FOUND;
    if (image_size > part->size)
        return ESP_ERR_INVALID_SIZE;

    ota_upload_session_t *session = calloc(1, sizeof(*session));
    if (!session)
        return ESP_ERR_NO_MEM;

    session->partition = part;
    esp_err_t err = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &session->ota);
    if (err != ESP_OK) {
        free(session);
        return err;
    }

    *out_session = session;
    return ESP_OK;
}

esp_err_t ota_manager_upload_write(ota_upload_session_t *session, const void *data, size_t len)
{
    if (!session || !data || len == 0)
        return ESP_ERR_INVALID_ARG;
    return esp_ota_write(session->ota, data, len);
}

esp_err_t ota_manager_upload_finish(ota_upload_session_t *session)
{
    if (!session)
        return ESP_ERR_INVALID_ARG;

    esp_err_t err = esp_ota_end(session->ota);
    if (err == ESP_OK)
        err = esp_ota_set_boot_partition(session->partition);
    free(session);
    return err;
}

void ota_manager_upload_abort(ota_upload_session_t *session)
{
    if (!session)
        return;
    esp_ota_abort(session->ota);
    free(session);
}
