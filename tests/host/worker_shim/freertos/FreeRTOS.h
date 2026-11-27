// SPDX-License-Identifier: GPL-3.0-only
#ifndef SKAC_TEST_FREERTOS_H
#define SKAC_TEST_FREERTOS_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <pthread.h>
#define configSUPPORT_STATIC_ALLOCATION 1
#define configUSE_TIME_SLICING 1
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
#define tskIDLE_PRIORITY 0u
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
typedef uint32_t StackType_t;
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    uint8_t *bytes;
    size_t size;
    bool full, stop;
} StaticQueue_t;
typedef StaticQueue_t *QueueHandle_t;
typedef struct { pthread_t thread; } StaticTask_t;
typedef StaticTask_t *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
#endif
