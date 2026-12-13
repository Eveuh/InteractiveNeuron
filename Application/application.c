/**
 * @file app_main.c
 * @brief Application entry point.
 * @author Philipp Schilk, 2024
 */

#include "application.h"
#include "main.h"
#include "hardware_map.h"
#include "menu.h"
#include "neuron.h"

#include "FreeRTOS.h"
#include "stm32l4xx_hal.h"
#include "task.h"
#include <inttypes.h>
#include <stdio.h>

// ==== Static Variables =======================================================

#define STACK_SIZE 512 // 2 KiB for the interactive UART mapping/formatting.

// Set to 0 to skip the hardware test and run the neuron/menu normally.
#define HARDWARE_TEST_ENABLED 1
#define HARDWARE_MAPPING_ENABLED 0 // Set to 1 to review/edit the saved physical map.

// Confirmed physical names; these defaults are stored with the firmware.
const char hw_led_names[16] = {
  [0] = '-',
  [HW_LED_A_BIT] = 'a', [HW_LED_B_BIT] = 'b', [HW_LED_C_BIT] = 'c',
  [HW_LED_D_BIT] = 'd', [HW_LED_E_BIT] = 'e', [HW_LED_F_BIT] = 'f',
  [HW_LED_AXON_1_BIT] = '1',
  [8] = '-',
  [HW_LED_AXON_2_BIT] = '2', [HW_LED_AXON_3_BIT] = '3',
  [HW_LED_AXON_4_BIT] = '4', [HW_LED_AXON_5_BIT] = '5',
  [HW_SOMA_LED_BIT] = 's',
  [14] = '-', [15] = '-'
};
const int8_t hw_touch_channels[3] = {
  HW_TOUCH_E1_CHANNEL, HW_TOUCH_E2_CHANNEL, HW_TOUCH_I_CHANNEL
};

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

// ==== Prototype board hardware test ==========================================

static void hardware_gpio_init(void) {
  __HAL_RCC_GPIOA_CLK_ENABLE();

  // Set output levels before enabling output mode to avoid extra clock edges.
  HAL_GPIO_WritePin(GPIOA, HW_DATA_PIN | HW_CLOCK_PIN | HW_LATCH_PIN, GPIO_PIN_RESET);
  GPIO_InitTypeDef gpio = {0};
  gpio.Pin = HW_DATA_PIN | HW_CLOCK_PIN | HW_LATCH_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &gpio);

  gpio.Pin = HW_TOUCH_T1_PIN | HW_TOUCH_T2_PIN | HW_TOUCH_T3_PIN;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_NOPULL; // Touch modules provide their own digital output.
  HAL_GPIO_Init(GPIOA, &gpio);
}

// Slow the signal transitions for the initial wiring test.
// This is not a calibrated time delay.
static void hardware_signal_pause(void) {
  for (volatile uint32_t i = 0; i < 100; i++) {
    __NOP();
  }
}

static void hardware_led_write(uint16_t pattern) {
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_RESET);
  // Send the second chip's byte first; bits 0..7 end up in chip A.
  for (int bit = 15; bit >= 0; bit--) {
    GPIO_PinState level = (pattern & (uint16_t)(1UL << bit)) ? GPIO_PIN_SET : GPIO_PIN_RESET;
    HAL_GPIO_WritePin(GPIOA, HW_DATA_PIN, level);
    hardware_signal_pause();
    HAL_GPIO_WritePin(GPIOA, HW_CLOCK_PIN, GPIO_PIN_SET);
    hardware_signal_pause();
    HAL_GPIO_WritePin(GPIOA, HW_CLOCK_PIN, GPIO_PIN_RESET);
    hardware_signal_pause();
  }
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_SET);
  hardware_signal_pause();
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_RESET);
}

static uint8_t hardware_touch_read(void) {
  uint8_t values = 0;
  if (HAL_GPIO_ReadPin(GPIOA, HW_TOUCH_T1_PIN) == GPIO_PIN_SET) values |= 1U;
  if (HAL_GPIO_ReadPin(GPIOA, HW_TOUCH_T2_PIN) == GPIO_PIN_SET) values |= 2U;
  if (HAL_GPIO_ReadPin(GPIOA, HW_TOUCH_T3_PIN) == GPIO_PIN_SET) values |= 4U;
  return values;
}

// ==== Physical LED and touch mapping =========================================
// Confirmed defaults are loaded from firmware; UART edits remain RAM-only.
typedef struct {
  char led_names[16];
  int8_t touch_channels[3]; // Logical E1, E2, I -> raw channel 0, 1, 2.
  int8_t pending_touch;     // Last individually touched channel, retained after release.
  uint8_t baseline;
  unsigned int led_channel;
  bool touch_mode;
} HardwareMapping;

static const char *const mapping_roles[3] = {"E1", "E2", "I"};
static const char *const mapping_gpio[3] = {"PA0", "PA1", "PA8"};

static void hardware_mapping_init(HardwareMapping *map) {
  for (unsigned int i = 0; i < 16; i++) map->led_names[i] = hw_led_names[i];
  for (unsigned int i = 0; i < 3; i++) map->touch_channels[i] = hw_touch_channels[i];
  map->pending_touch = -1;
  map->led_channel = 0;
  map->touch_mode = false;
  map->baseline = hardware_touch_read();
}

static void hardware_mapping_help(const HardwareMapping *map) {
  if (map->touch_mode) {
    printf("TOUCH MODE: touch ONE pad, release it, then send 1=E1, 2=E2 or i=I.\r\n");
    printf("r: recapture baseline with all pads released. The latest touched pad is remembered.\r\n");
  } else {
    printf("LED MODE: send a-f or 1-5 to name the lit LED; -: unused.\r\n");
    printf("n: skip unassigned; p: previous. Soma B Q5 stays on in the background.\r\n");
    printf("Board UP/DOWN also browse outputs without assigning a name.\r\n");
  }
  printf("m: mapping summary; t: touch mode; l: LED mode; h: help; q/board ENTER: exit.\r\n");
}

static void hardware_mapping_show_led(const HardwareMapping *map) {
  unsigned int bit = map->led_channel;
  unsigned int q = bit % 8;
  hardware_led_write((uint16_t)((1UL << HW_SOMA_LED_BIT) | (1UL << bit)));
  printf("\r\nIDENTIFY: chip %c Q%u, pin %u, bit %u, current name=%c\r\n",
         bit < 8 ? 'A' : 'B', q, q == 0 ? 15U : q, bit, map->led_names[bit]);
  printf("Name the newly lit LED, or send - if only the soma is lit.\r\n");
}

static void hardware_mapping_summary(const HardwareMapping *map) {
  printf("\r\n=== HARDWARE MAP (UART EDITS ARE RAM-ONLY) ===\r\n");
  printf("| Bit | Chip | Output | Pin | Label      |\r\n");
  printf("| --- | ---- | ------ | --- | ---------- |\r\n");
  for (unsigned int bit = 0; bit < 16; bit++) {
    unsigned int q = bit % 8;
    char name[2] = {map->led_names[bit], '\0'};
    const char *label = name;
    if (name[0] == 's') label = "soma";
    else if (name[0] == '?') label = "unassigned";
    else if (name[0] == '-') label = "unused";
    printf("| %3u | %4c | Q%-5u | %3u | %-10s |\r\n", bit, bit < 8 ? 'A' : 'B',
           q, q == 0 ? 15U : q, label);
  }
  printf("\r\n| Role | Raw input | GPIO |\r\n");
  printf("| ---- | --------- | ---- |\r\n");
  for (unsigned int role = 0; role < 3; role++) {
    int channel = map->touch_channels[role];
    if (channel >= 0) {
      printf("| %-4s | T%-8u | %-4s |\r\n", mapping_roles[role],
             (unsigned int)channel + 1U, mapping_gpio[channel]);
    } else {
      printf("| %-4s | %-9s | %-4s |\r\n", mapping_roles[role], "unknown", "? ");
    }
  }
  printf("Baseline raw: PA0=%u PA1=%u PA8=%u\r\n",
         (unsigned int)(map->baseline & 1U), (unsigned int)((map->baseline >> 1) & 1U),
         (unsigned int)((map->baseline >> 2) & 1U));
}

// Scan only connected, named LEDs; keep soma on between every update.
static unsigned int hardware_next_scan_led(unsigned int current) {
  for (unsigned int i = 0; i < 16; i++) {
    current = (current + 1U) % 16U;
    if (current != HW_SOMA_LED_BIT && hw_led_names[current] != '-' && hw_led_names[current] != '?') {
      return current;
    }
  }
  return HW_SOMA_LED_BIT;
}

static void hardware_scan_run(void) {
  const uint16_t soma_mask = HW_LED_MASK(HW_SOMA_LED_BIT);
  hardware_led_write(soma_mask);
  printf("\r\n=== NAMED HARDWARE TEST ===\r\n");
  printf("Soma stays ON; a,b,c,d,e,f,1,2,3,4,5 scan every 750 ms.\r\n");
  printf("Unused outputs are skipped. ENTER turns all LEDs off and returns to the menu.\r\n");
  printf("Touch roles: E1=PA0 (T1), E2=PA8 (T3), I=PA1 (T2).\r\n");
  printf("Keep touch pads clear for the first second.\r\n");
  vTaskDelay(pdMS_TO_TICKS(1000));

  HardwareMapping saved;
  hardware_mapping_init(&saved);
  hardware_mapping_summary(&saved);
  uint8_t previous_touch = 0xFF;
  GPIO_PinState previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
  TickType_t previous_led_tick = xTaskGetTickCount();
  unsigned int bit = 15;
  bool first_step = true;
  while (1) {
    TickType_t now = xTaskGetTickCount();
    if (first_step || (TickType_t)(now - previous_led_tick) >= pdMS_TO_TICKS(750)) {
      bit = hardware_next_scan_led(bit);
      uint16_t pattern = soma_mask | HW_LED_MASK(bit);
      hardware_led_write(pattern);
      unsigned int q = bit % 8U;
      printf("LED %c: chip %c Q%u (pin %u), mask=0x%04X -- soma ON\r\n",
             hw_led_names[bit], bit < 8 ? 'A' : 'B', q, q == 0 ? 15U : q, (unsigned int)pattern);
      previous_led_tick = now;
      first_step = false;
    }
    uint8_t touch = hardware_touch_read();
    if (touch != previous_touch) {
      printf("TOUCH: E1(PA0)=%u E2(PA8)=%u I(PA1)=%u [raw levels]\r\n",
             (unsigned int)((touch >> HW_TOUCH_E1_CHANNEL) & 1U),
             (unsigned int)((touch >> HW_TOUCH_E2_CHANNEL) & 1U),
             (unsigned int)((touch >> HW_TOUCH_I_CHANNEL) & 1U));
      previous_touch = touch;
    }
    GPIO_PinState enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
    if (previous_enter == GPIO_PIN_SET && enter == GPIO_PIN_RESET) {
      hardware_led_write(0);
      printf("Hardware test stopped. Starting neuron/menu.\r\n");
      return;
    }
    previous_enter = enter;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static void hardware_mapping_touch_event(HardwareMapping *map, uint8_t raw, uint8_t previous) {
  if (!map->touch_mode) return;
  uint8_t active = raw ^ map->baseline;
  uint8_t newly_active = active & (raw ^ previous);
  if (newly_active == 0) return; // A release keeps the pending pad selected.
  if ((active & (active - 1U)) != 0) {
    map->pending_touch = -1;
    printf("Several pads active: release them and touch ONE pad.\r\n");
    return;
  }
  map->pending_touch = active == 1 ? 0 : active == 2 ? 1 : 2;
  printf("SELECTED TOUCH: T%u (%s). Release it, then send 1=E1, 2=E2 or i=I.\r\n",
         (unsigned int)map->pending_touch + 1U, mapping_gpio[map->pending_touch]);
}

static void hardware_mapping_assign_touch(HardwareMapping *map, unsigned int role) {
  uint8_t active = hardware_touch_read() ^ map->baseline;
  if (active != 0 && (active & (active - 1U)) != 0) {
    map->pending_touch = -1;
    printf("Several pads active: release them and touch ONE pad before naming it.\r\n");
    return;
  }
  int channel = active == 0 ? map->pending_touch : active == 1 ? 0 : active == 2 ? 1 : 2;
  if (channel < 0) {
    printf("Touch one pad first, then send its role key.\r\n");
    return;
  }
  // Reassignment keeps each physical channel attached to at most one role.
  for (unsigned int i = 0; i < 3; i++) {
    if (i != role && map->touch_channels[i] == channel) map->touch_channels[i] = -1;
  }
  map->touch_channels[role] = (int8_t)channel;
  map->pending_touch = -1;
  printf("ASSIGNED TOUCH: %s -> T%u (%s)\r\n", mapping_roles[role], (unsigned int)channel + 1U, mapping_gpio[channel]);
  if (map->touch_channels[0] >= 0 && map->touch_channels[1] >= 0 && map->touch_channels[2] >= 0) {
    hardware_mapping_summary(map);
  }
}

static bool hardware_mapping_command(HardwareMapping *map, uint8_t key) {
  if (key >= 'A' && key <= 'Z') key = (uint8_t)(key - 'A' + 'a');
  if (key == '\r' || key == '\n' || key == ' ') return true;
  if (key == 'q') return false;
  if (key == 'h') { hardware_mapping_help(map); return true; }
  if (key == 'm') { hardware_mapping_summary(map); return true; }
  if (key == 't') {
    map->touch_mode = true;
    map->pending_touch = -1;
    hardware_led_write((uint16_t)(1UL << HW_SOMA_LED_BIT));
    hardware_mapping_help(map);
    return true;
  }
  if (key == 'l') {
    map->touch_mode = false;
    map->pending_touch = -1;
    if (map->led_channel >= 16) map->led_channel = 0;
    hardware_mapping_show_led(map);
    hardware_mapping_help(map);
    return true;
  }
  if (map->touch_mode) {
    if (key == 'r') {
      map->baseline = hardware_touch_read();
      map->pending_touch = -1;
      printf("Baseline recorded. Release all pads before using r.\r\n");
    } else if (key == '1' || key == '2' || key == 'i') {
      hardware_mapping_assign_touch(map, key == '1' ? 0U : key == '2' ? 1U : 2U);
    } else {
      printf("Touch mode: touch/release a pad, then send 1, 2 or i; h for help.\r\n");
    }
    return true;
  }
  if (key == 'p') {
    if (map->led_channel > 0) map->led_channel--;
    if (map->led_channel == HW_SOMA_LED_BIT) map->led_channel--;
    hardware_mapping_show_led(map);
    return true;
  }
  bool name = (key >= 'a' && key <= 'f') || (key >= '1' && key <= '5') || key == '-';
  if (!name && key != 'n') { printf("Unknown LED command; h for help.\r\n"); return true; }
  if (name) {
    if (key != '-') {
      for (unsigned int bit = 0; bit < 16; bit++) {
        if (bit != map->led_channel && map->led_names[bit] == (char)key) {
          printf("Name %c already belongs to bit %u. Use p/l to review it first.\r\n", key, bit);
          return true;
        }
      }
    }
    map->led_names[map->led_channel] = (char)key;
    printf("ASSIGNED LED: %c -> bit %u (%c Q%u)\r\n", key, map->led_channel,
           map->led_channel < 8 ? 'A' : 'B', map->led_channel % 8);
  }
  map->led_channel++;
  if (map->led_channel == HW_SOMA_LED_BIT) map->led_channel++;
  if (map->led_channel >= 16) {
    hardware_mapping_summary(map);
    map->touch_mode = true;
    map->pending_touch = -1;
    hardware_led_write((uint16_t)(1UL << HW_SOMA_LED_BIT));
    hardware_mapping_help(map);
  } else {
    hardware_mapping_show_led(map);
  }
  return true;
}

static void hardware_mapping_run(void) {
  static HardwareMapping map;
  hardware_mapping_init(&map);
  hardware_led_write((uint16_t)(1UL << HW_SOMA_LED_BIT));
  printf("\r\n=== PHYSICAL LED / TOUCH MAPPING ===\r\n");
  printf("LED names and touch roles are assigned by observation, not guessed from the wires.\r\n");
  printf("Saved defaults loaded. New UART edits are RAM-only: copy the m summary.\r\n");
  printf("Keep all touch pads clear for one second...\r\n");
  vTaskDelay(pdMS_TO_TICKS(1000));
  map.baseline = hardware_touch_read();
  hardware_mapping_help(&map);
  hardware_mapping_show_led(&map);

  uint8_t previous_touch = 0xFF;
  GPIO_PinState previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
  GPIO_PinState previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
  GPIO_PinState previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
  while (1) {
    uint8_t touch = hardware_touch_read();
    if (touch != previous_touch) {
      printf("RAW TOUCH: T1(PA0)=%u T2(PA1)=%u T3(PA8)=%u\r\n",
             (unsigned int)(touch & 1U), (unsigned int)((touch >> 1) & 1U),
             (unsigned int)((touch >> 2) & 1U));
      hardware_mapping_touch_event(&map, touch, previous_touch);
      previous_touch = touch;
    }
    // Ignore a possible overrun caused by unused CR/LF bytes from a terminal.
    // Commands are single characters; this is a diagnostic polling interface.
    __HAL_UART_CLEAR_OREFLAG(&huart2);
    uint8_t key;
    if (HAL_UART_Receive(&huart2, &key, 1, 0) == HAL_OK && !hardware_mapping_command(&map, key)) break;

    GPIO_PinState enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
    GPIO_PinState up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
    GPIO_PinState down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
    if (previous_enter == GPIO_PIN_SET && enter == GPIO_PIN_RESET) break;
    if (!map.touch_mode) {
      if (previous_up == GPIO_PIN_SET && up == GPIO_PIN_RESET) hardware_mapping_command(&map, 'p');
      if (previous_down == GPIO_PIN_SET && down == GPIO_PIN_RESET) hardware_mapping_command(&map, 'n');
    }
    previous_enter = enter; previous_up = up; previous_down = down;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  hardware_mapping_summary(&map);
  hardware_led_write(0);
  printf("Mapping stopped. Starting neuron/menu; copy the summary before reset.\r\n");
}

// ==== Task 1 =================================================================
void task1_entry(void *args) {
  UNUSED(args);

  // Inform tonbandgeraet that the RTOS has started running:
  tband_freertos_scheduler_started();

  hardware_gpio_init();
  hardware_led_write(0);
  if (HARDWARE_TEST_ENABLED) {
    if (HARDWARE_MAPPING_ENABLED) hardware_mapping_run();
    else hardware_scan_run();
  }

  // --------INITIALISATIONS--------
  NeuronState neuron;
  neuron_init(&neuron);
  // Simulate 200 ms with no injected current.
  for (int i = 0; i < 20000; i++) {
    neuron_step_current_clamp(&neuron, 0.0f, 6.3f, 0.01f);
  }
  printf("Settled voltage: %ld uV\r\n", (long)(neuron.V_m * 1000.0f));

  // Apply a 10 uA/cm2 pulse from 10 to 11 ms after settling.
  // Capture every simulation step; transmit the trace afterward.
  voltage_trace[0] = neuron.V_m;
  for (int i = 0; i < 5000; i++) {
    float t_ms = (float)i * 0.01f;
    float J_cmd = current_pulse(t_ms, 10.0f);
    neuron_step_current_clamp(&neuron, J_cmd, 6.3f, 0.01f);
    voltage_trace[i + 1] = neuron.V_m;
  }

  MenuState menu;
  menu_init(&menu);
  // --------DETECT BUTTONS---------
  menu_print(&menu);
  GPIO_PinState previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
  GPIO_PinState previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
  GPIO_PinState previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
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
