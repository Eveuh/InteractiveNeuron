/**
 * @file buttons.c
 * @brief old button-polling example (not the active menu task)
 * @author Eve Marceau
 */

#include "buttons.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"

// old sequential button test (not created by app_main)
void task_btn_entry(void *args) {
  UNUSED(args);

  while (1) {
    // LEFT BUTTON
    // Wait for the "LEFT" button to be pressed:
    while (HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin) != GPIO_PIN_RESET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    // Wait for the "LEFT" button to be released again:
    while (HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin) != GPIO_PIN_SET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    // RIGHT BUTTON
    while (HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin) != GPIO_PIN_RESET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    while (HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin) != GPIO_PIN_SET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    while (HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin) != GPIO_PIN_SET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    // UP BUTTON
    while (HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin) != GPIO_PIN_RESET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    while (HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin) != GPIO_PIN_SET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    // DOWN BUTTON
    while (HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin) != GPIO_PIN_RESET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    while (HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin) != GPIO_PIN_SET) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    // ENTER BUTTON
    while (HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin) != GPIO_PIN_RESET) {

      vTaskDelay(pdMS_TO_TICKS(50));
    }
  }
}
