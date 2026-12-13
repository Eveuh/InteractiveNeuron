/**
 * @file app_main.c
 * @brief Application entry point.
 * @author Philipp Schilk, 2024
 */

#include "application.h"
#include "main.h"
#include "menu.h"
#include "neuron.h"

#include "FreeRTOS.h"
#include "stm32l4xx_hal.h"
#include "task.h"
#include <inttypes.h>
#include <stdio.h>

// ==== Static Variables =======================================================

#define STACK_SIZE 200

TaskHandle_t task1 = 0;              // Task handle.
StaticTask_t task1_tcb = {0};        // Task tcb.
StackType_t task1_stack[STACK_SIZE]; // Task stack.

// Initial voltage plus 5,000 simulation steps (50 ms at 0.01 ms).
static float voltage_trace[5001];

// Time [ms], amplitude and returned current [µA/cm²]
static float current_pulse(float t_ms, float amplitude) {
  if (t_ms >= 10.0f && t_ms < 11.0f) {
    return amplitude;
  }
  return 0.0f;
}

static float voltage_step(float t_ms, float V_hold, float V_step) {
  if (t_ms < 10.0f) {
    return V_hold;
  }
  if (t_ms < 10.1f) {
    float fraction = (t_ms - 10.0f) / 0.1f;
    return V_hold + fraction * (V_step - V_hold);
  }
  return V_step;
}

static void print_voltage_trace(void) {
  printf("t_us,V_m_uV\r\n");
  for (uint32_t i = 0; i <= 5000; i += 10) {
    unsigned long tsim = (unsigned long)(i * 10U);
    long voltage = (long)(voltage_trace[i] * 1000.0f);
    printf("%lu,%ld\r\n", tsim, voltage);
  }
}

static void run_current_pulse(float amplitude) {
  NeuronState neuron;
  neuron_init(&neuron);
  // neuron_clamp_current(&neuron, 0.0f);
  float J_clamp_test = neuron_clamp_current(&neuron, 0.0f);
  // Simulate 200 ms with no injected current.
  for (int i = 0; i < 20000; i++) {
    neuron_step_current_clamp(&neuron, 0.0f, 6.3f, 0.01f);
  }
  printf("Settled voltage: %ld uV\r\n", (long)(neuron.V_m * 1000.0f));

  // Capture every simulation step; transmit the trace afterward.
  voltage_trace[0] = neuron.V_m;
  for (int i = 0; i < 5000; i++) {
    float t_ms = (float)i * 0.01f;
    float J_cmd = current_pulse(t_ms, amplitude);
    neuron_step_current_clamp(&neuron, J_cmd, 6.3f, 0.01f);
    voltage_trace[i + 1] = neuron.V_m;
  }
  print_voltage_trace();
}

// ==== Task 1 =================================================================
void task1_entry(void *args) {
  UNUSED(args);

  // Inform tonbandgeraet that the RTOS has started running:
  tband_freertos_scheduler_started();
  // --------INITIALISATIONS--------
  MenuState menu;
  menu_init(&menu);
  // --------DETECT BUTTONS---------
  menu_print(&menu);
  GPIO_PinState previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
  GPIO_PinState previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
  GPIO_PinState previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
  GPIO_PinState previous_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
  while (1) {
    GPIO_PinState current_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
    if (previous_enter == GPIO_PIN_SET && current_enter == GPIO_PIN_RESET) {
      menu_enter(&menu);
      menu_print(&menu);
    }
    previous_enter = current_enter;
    GPIO_PinState current_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
    GPIO_PinState current_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
    if (previous_up == GPIO_PIN_SET && current_up == GPIO_PIN_RESET) {
      menu_up(&menu);
      menu_print(&menu);
    }
    if (previous_down == GPIO_PIN_SET && current_down == GPIO_PIN_RESET) {
      menu_down(&menu);
      menu_print(&menu);
    }
    previous_up = current_up;
    previous_down = current_down;

    GPIO_PinState current_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
    if (previous_right == GPIO_PIN_SET && current_right == GPIO_PIN_RESET && menu.screen == SHOW_SELECTION) {
      if (menu.running_modes.clamp == CURRENT_CLAMP && menu.running_modes.stimulus == ELECTRICAL) {
        printf("\r\nRunning current pulse: 10 uA/cm2, 1 ms\r\n");
        run_current_pulse(10.0f);
      } else {
        printf("\r\nThis experiment is not implemented yet.\r\n");
      }
      menu_print(&menu);
      previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
      previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
      previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
      current_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
    }
    previous_right = current_right;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ==== Entry Point ============================================================

/**
 * @brief Application Entry Point.
 *
 * Initializes all RTOS resources & starts the scheduler. If this is done successfully,
 * it never returns and hands control to FreeRTOS. If initialization fails, it returns
 * an error code.
 */
int app_main(void) {
  // Start tracer acquisition:
  tband_gather_system_metadata();
  if (tband_trigger_snapshot() != 0) return 1;

  // Create task 1:
  task1 = xTaskCreateStatic(task1_entry, // Function that implements the task.
                            "task1",     // Text name for the task.
                            STACK_SIZE,  // Number of indexes in the stack array.
                            0,           // Parameter passed into the task.
                            2,           // Priority at which the task is created.
                            task1_stack, // Array to use as the task's stack.
                            &task1_tcb); // Variable to hold the task's TCB.

  // Check for error:
  if (task1 == 0) return 1;

  // Start the FreeRTOS scheduler to allow tasks to run:
  vTaskStartScheduler(); // never returns
  return 0;
}