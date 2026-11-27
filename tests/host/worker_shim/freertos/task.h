// SPDX-License-Identifier: GPL-3.0-only
#include "FreeRTOS.h"
TaskHandle_t xTaskCreateStatic(TaskFunction_t function, const char *name, uint32_t bytes,
    void *parameter, UBaseType_t priority, StackType_t *stack, StaticTask_t *control);
void vTaskSuspend(TaskHandle_t task);
