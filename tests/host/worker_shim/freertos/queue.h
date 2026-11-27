// SPDX-License-Identifier: GPL-3.0-only
#include "FreeRTOS.h"
QueueHandle_t xQueueCreateStatic(UBaseType_t count, UBaseType_t size, uint8_t *bytes, StaticQueue_t *control);
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait);
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait);
void vQueueDelete(QueueHandle_t queue);
