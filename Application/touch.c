/**
 * @file touch.c
 * @brief touch levels + new-press detection
 */

#include "touch.h"
#include "hardware_map.h"

// configure the three touch inputs (pull-down)
void touch_init(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();
  GPIO_InitTypeDef gpio = {0};
  gpio.Pin = HW_TOUCH_E1_PIN | HW_TOUCH_E2_PIN | HW_TOUCH_I_PIN;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_PULLDOWN;
  HAL_GPIO_Init(GPIOA, &gpio);
}

// mask of touched inputs (1 = touched, 0 = released)
uint8_t touch_read_levels(void) {
  uint8_t levels = 0U;
  if (HAL_GPIO_ReadPin(GPIOA, HW_TOUCH_E1_PIN) == GPIO_PIN_SET) levels |= TOUCH_E1_MASK;
  if (HAL_GPIO_ReadPin(GPIOA, HW_TOUCH_E2_PIN) == GPIO_PIN_SET) levels |= TOUCH_E2_MASK;
  if (HAL_GPIO_ReadPin(GPIOA, HW_TOUCH_I_PIN) == GPIO_PIN_SET) levels |= TOUCH_I_MASK;
  return levels;
}

// new touches only (caller must update the previous levels)
uint8_t touch_new_presses(uint8_t current, uint8_t previous) { return current & (uint8_t)~previous; }
