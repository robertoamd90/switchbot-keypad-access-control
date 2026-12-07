// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#define ESP_LOGE(tag,...) ((void)(tag))
#define ESP_LOGI(tag,...) ((void)(tag))
#ifdef SKAC_HTTP_HOST_TEST
void skac_test_log_warning(const char *tag, const char *format, ...);
#define ESP_LOGW skac_test_log_warning
#endif
