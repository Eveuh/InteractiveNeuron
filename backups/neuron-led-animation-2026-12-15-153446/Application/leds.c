#include "leds.h"
#include "hardware_map.h"

static uint16_t current_pattern;

static void leds_signal_pause(void) {
  for (volatile uint32_t i = 0; i < 100; i++) {
    __NOP();
  }
}

void leds_write(uint16_t pattern) {
  pattern &= (uint16_t)~HW_UNUSED_LED_MASK;
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_RESET);
  for (int bit = 15; bit >= 0; bit--) {
    GPIO_PinState level = (pattern & (uint16_t)(1UL << bit)) ? GPIO_PIN_SET : GPIO_PIN_RESET;
    HAL_GPIO_WritePin(GPIOA, HW_DATA_PIN, level);
    leds_signal_pause();
    HAL_GPIO_WritePin(GPIOA, HW_CLOCK_PIN, GPIO_PIN_SET);
    leds_signal_pause();
    HAL_GPIO_WritePin(GPIOA, HW_CLOCK_PIN, GPIO_PIN_RESET);
    leds_signal_pause();
  }
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_SET);
  leds_signal_pause();
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_RESET);
  current_pattern = pattern;
}

void leds_init(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();
  HAL_GPIO_WritePin(GPIOA, HW_DATA_PIN | HW_CLOCK_PIN | HW_LATCH_PIN, GPIO_PIN_RESET);
  GPIO_InitTypeDef gpio = {0};
  gpio.Pin = HW_DATA_PIN | HW_CLOCK_PIN | HW_LATCH_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &gpio);
  leds_write(0U);
}

void leds_soma(bool on) {
  uint16_t mask = HW_LED_MASK(HW_SOMA_LED_BIT);
  uint16_t next = on ? (uint16_t)(current_pattern | mask)
                     : (uint16_t)(current_pattern & (uint16_t)~mask);
  leds_write(next);
}
