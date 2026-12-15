#include "FreeRTOS.h"
TaskHandle_t xTaskCreateStatic(void (*entry)(void *), const char *name, uint32_t size, void *args, uint32_t priority, StackType_t *stack, StaticTask_t *tcb);
void vTaskStartScheduler(void);
void vTaskDelay(TickType_t delay);
TickType_t xTaskGetTickCount(void);

BaseType_t xTaskDelayUntil(TickType_t *wake, TickType_t period);
