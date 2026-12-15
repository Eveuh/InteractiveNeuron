#ifndef MOCK_RTOS_H
#define MOCK_RTOS_H
#include <stdint.h>
typedef void *TaskHandle_t;
typedef struct { int unused; } StaticTask_t;
typedef uint32_t StackType_t;
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(x) (x)
typedef int32_t BaseType_t;
#define pdFALSE 0
#define pdTRUE 1
#define portTICK_PERIOD_MS 1U
#endif
