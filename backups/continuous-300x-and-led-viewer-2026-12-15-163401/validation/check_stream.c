#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "task.h"
#include "live_stream.h"

UART_HandleTypeDef huart2;
static uint32_t tick, sent_at, aborted;
static const uint8_t *saved_data;
static uint16_t saved_length;
static bool enabled, stalled, rejected;

void HAL_NVIC_ClearPendingIRQ(int irq) { assert(irq == USART2_IRQn); }
void HAL_NVIC_SetPriority(int irq, uint32_t priority, uint32_t subpriority) {
  assert(irq == USART2_IRQn && priority == 5U && subpriority == 0U);
}
void HAL_NVIC_EnableIRQ(int irq) { assert(irq == USART2_IRQn); enabled = true; }
void HAL_NVIC_DisableIRQ(int irq) { assert(irq == USART2_IRQn); enabled = false; }
TickType_t xTaskGetTickCount(void) { return tick; }
void vTaskDelay(TickType_t delay) {
  tick += delay;
  if (!stalled && (uint32_t)(tick - sent_at) >= 2U) huart2.gState = HAL_UART_STATE_READY;
}
HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef *uart, const uint8_t *data, uint16_t length) {
  assert(uart == &huart2 && enabled);
  if (rejected) return HAL_ERROR;
  saved_data = data;
  saved_length = length;
  sent_at = tick;
  uart->gState = HAL_UART_STATE_BUSY_TX;
  return HAL_OK;
}
HAL_StatusTypeDef HAL_UART_AbortTransmit(UART_HandleTypeDef *uart) {
  assert(uart == &huart2);
  aborted++;
  uart->gState = HAL_UART_STATE_READY;
  return HAL_OK;
}

int main(void) {
  live_stream_begin();
  char line[] = "sample one\r\n";
  assert(live_stream_send(line, sizeof(line) - 1U));
  assert(saved_data != (uint8_t *)line && saved_length == sizeof(line) - 1U);
  memset(line, 'x', sizeof(line) - 1U);
  assert(memcmp(saved_data, "sample one\r\n", saved_length) == 0);
  assert(!live_stream_send("overwrite", 9));
  assert(memcmp(saved_data, "sample one\r\n", saved_length) == 0);
  assert(live_stream_finish() && !enabled && aborted == 0);
  live_stream_begin();
  assert(!live_stream_send(NULL, 1));
  assert(!live_stream_send("", 0));
  assert(!live_stream_send(line, 257));
  rejected = true;
  assert(!live_stream_send("fail", 4));
  rejected = false;
  tick = UINT32_MAX - 20U;
  stalled = true;
  assert(live_stream_send("stalled", 7));
  uint32_t started = tick;
  assert(!live_stream_finish());
  assert((uint32_t)(tick - started) == 100U);
  assert(aborted == 1 && !enabled && huart2.gState == HAL_UART_STATE_READY);
  puts("UART: persistent buffer, busy rejection, error handling and bounded drain across timer wrap passed.");
  return 0;
}
