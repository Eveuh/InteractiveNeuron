#ifndef MOCK_MAIN_H
#define MOCK_MAIN_H
#include <stdbool.h>
#include <stdint.h>
#define UNUSED(x) ((void)(x))
typedef struct { int unused; } ADC_HandleTypeDef;
extern ADC_HandleTypeDef hadc1;
typedef enum { GPIO_PIN_RESET, GPIO_PIN_SET } GPIO_PinState;
typedef enum { HAL_OK, HAL_ERROR } HAL_StatusTypeDef;
#define BTN_ENTER_GPIO_Port 0
#define BTN_UP_GPIO_Port 0
#define BTN_DWN_GPIO_Port 0
#define BTN_R_GPIO_Port 0
#define BTN_ENTER_Pin 1
#define BTN_UP_Pin 2
#define BTN_DWN_Pin 4
#define BTN_R_Pin 8
#define BTN_L_Pin 16
#define BTN_L_GPIO_Port 0
#define GPIOA 1
#define GPIO_MODE_INPUT 0
#define GPIO_MODE_OUTPUT_PP 1
#define GPIO_NOPULL 0
#define GPIO_SPEED_FREQ_LOW 0
#define __NOP() ((void)0)
#define __HAL_RCC_GPIOA_CLK_ENABLE() fake_gpio_clock()
typedef struct { uint32_t Pin, Mode, Pull, Speed; } GPIO_InitTypeDef;
void fake_gpio_clock(void);
void HAL_GPIO_Init(int port, GPIO_InitTypeDef *gpio);
void HAL_GPIO_WritePin(int port, uint32_t pin, GPIO_PinState value);
GPIO_PinState HAL_GPIO_ReadPin(int port, uint32_t pin);
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *adc, uint32_t timeout);
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc);
void tband_freertos_scheduler_started(void);
void tband_gather_system_metadata(void);
int tband_trigger_snapshot(void);
#define GPIO_PIN_0 (1U << 0)
#define GPIO_PIN_1 (1U << 1)
#define GPIO_PIN_2 (1U << 2)
#define GPIO_PIN_3 (1U << 3)
#define GPIO_PIN_4 (1U << 4)
#define GPIO_PIN_5 (1U << 5)
#define GPIO_PIN_6 (1U << 6)
#define GPIO_PIN_7 (1U << 7)
#define GPIO_PIN_8 (1U << 8)
#define GPIO_PIN_9 (1U << 9)
#define GPIO_PIN_10 (1U << 10)
#define GPIO_PIN_11 (1U << 11)
#define GPIO_PIN_12 (1U << 12)
#define GPIO_PIN_13 (1U << 13)
#define GPIO_PIN_14 (1U << 14)
#define GPIO_PIN_15 (1U << 15)
typedef struct { uint32_t gState; } UART_HandleTypeDef;
extern UART_HandleTypeDef huart2;
#define HAL_UART_STATE_READY 0U
#define HAL_UART_STATE_BUSY_TX 1U
#define USART2_IRQn 38
void HAL_NVIC_ClearPendingIRQ(int irq);
void HAL_NVIC_SetPriority(int irq, uint32_t priority, uint32_t subpriority);
void HAL_NVIC_EnableIRQ(int irq);
void HAL_NVIC_DisableIRQ(int irq);
HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef *uart, const uint8_t *data, uint16_t length);
HAL_StatusTypeDef HAL_UART_AbortTransmit(UART_HandleTypeDef *uart);
#endif
