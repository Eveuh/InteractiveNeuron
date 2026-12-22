/**
 * @file live_stream.c
 * @brief nonblocking live uart transmission
 */

#include "live_stream.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

// persistent buffer (hal still reads it after this function returns)
static uint8_t transmit_buffer[256];

// enable uart interrupts for live transmission
void live_stream_begin(void) {
  HAL_NVIC_ClearPendingIRQ(USART2_IRQn);
  HAL_NVIC_SetPriority(USART2_IRQn, 5U, 0U);
  HAL_NVIC_EnableIRQ(USART2_IRQn);
}

// copy + submit one row if uart is ready (false if busy)
bool live_stream_send(const char *line, uint16_t length) {
  if (line == NULL || length == 0U || length > sizeof(transmit_buffer)
      || huart2.gState != HAL_UART_STATE_READY) return false;
  // copy before starting the interrupt-driven transfer
  memcpy(transmit_buffer, line, length);
  return HAL_UART_Transmit_IT(&huart2, transmit_buffer, length) == HAL_OK;
}

// finish within 100 ms or abort (then disable uart interrupt)
bool live_stream_finish(void) {
  TickType_t started = xTaskGetTickCount();
  while (huart2.gState != HAL_UART_STATE_READY
         && (TickType_t)(xTaskGetTickCount() - started) < pdMS_TO_TICKS(100)) {
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  bool complete = huart2.gState == HAL_UART_STATE_READY;
  // abort if the transfer did not finish in time
  if (!complete) HAL_UART_AbortTransmit(&huart2);
  HAL_NVIC_DisableIRQ(USART2_IRQn);
  HAL_NVIC_ClearPendingIRQ(USART2_IRQn);
  return complete;
}
