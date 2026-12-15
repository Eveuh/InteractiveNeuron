/**
 * @file app_main.c
 * @brief Application entry point.
 * @author Philipp Schilk, 2024
 */

#include "application.h"
#include "leds.h"
#include "main.h"
#include "menu.h"
#include "neuron.h"
#include "potentiometer.h"
#include "synapse.h"
#include "touch.h"

#include "FreeRTOS.h"
#include "stm32l4xx_hal.h"
#include "task.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

// ==== Static Variables =======================================================

#define STACK_SIZE 512

TaskHandle_t task1 = 0;              // Task handle.
StaticTask_t task1_tcb = {0};        // Task tcb.
StackType_t task1_stack[STACK_SIZE]; // Task stack.

// Initial voltage plus 5,000 simulation steps (50 ms at 0.01 ms).
static float voltage_trace[5001];
static void run_synaptic_test(uint8_t inputs);
static void run_synaptic_interactive(Clamp clamp, float V_cmd);

typedef struct {
  float voltage;
  float sodium;
  float potassium;
  float leak;
  float capacitive;
  float clamp;
} VoltageClampSample;

static VoltageClampSample clamp_trace[501];

typedef struct {
  uint32_t wall_ms;
  float e1_current;
  float e2_current;
  float i_current;
  float clamp_current;
  uint8_t presses;
} SynapticSample;

static SynapticSample synaptic_trace[501];

typedef struct {
  uint16_t activity;
  bool spike;
} LedSample;

static LedSample led_trace[501];

static uint32_t led_time_ms(void) { return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS); }

static void store_led_sample(uint32_t index, const NeuronState *neuron, bool spike) {
  led_trace[index].activity = leds_channel_pattern(neuron_g_na(neuron), neuron_g_k(neuron));
  led_trace[index].spike = spike;
}

static void finish_led_animation(uint16_t activity, bool voltage_clamp) {
  while (leds_animation_active(led_time_ms())) {
    leds_experiment_update(activity, false, voltage_clamp, led_time_ms());
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  leds_experiment_reset();
}

static void replay_led_trace(bool voltage_clamp) {
  printf("LED replay: 50 ms simulated at 100x slowdown; axon sequence is illustrative.\r\n");
  leds_experiment_reset();
  TickType_t wake = xTaskGetTickCount();
  for (uint32_t i = 0; i <= 500U; i++) {
    leds_experiment_update(led_trace[i].activity, led_trace[i].spike, voltage_clamp, led_time_ms());
    if (i < 500U && xTaskDelayUntil(&wake, pdMS_TO_TICKS(10)) == pdFALSE) {
      wake = xTaskGetTickCount();
    }
  }
  finish_led_animation(led_trace[500].activity, voltage_clamp);
}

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

static float voltage_step_rate(float t_ms, float V_hold, float V_step) {
  if (t_ms >= 10.0f && t_ms < 10.1f) {
    return (V_step - V_hold) / 0.1f;
  }
  return 0.0f;
}

static void print_voltage_trace(float amplitude) {
  printf("t_us,V_m_uV,J_cmd_nA_cm2\r\n");
  for (uint32_t i = 0; i <= 5000; i += 10) {
    float t_ms = (float)i / 100.0f;
    printf("%lu,%ld,%ld\r\n", (unsigned long)(i * 10U), (long)lroundf(voltage_trace[i] * 1000.0f),
           (long)lroundf(current_pulse(t_ms, amplitude) * 1000.0f));
  }
}

static void print_clamp_trace(void) {
  printf("t_us,V_m_uV,J_Na_nA_cm2,J_K_nA_cm2,J_L_nA_cm2,J_C_nA_cm2,J_clamp_nA_cm2\r\n");
  for (uint32_t i = 0; i < 501; i++) {
    const VoltageClampSample *sample = &clamp_trace[i];
    printf("%lu,%ld,%ld,%ld,%ld,%ld,%ld\r\n", (unsigned long)(i * 100U), (long)lroundf(sample->voltage * 1000.0f),
           (long)lroundf(sample->sodium * 1000.0f), (long)lroundf(sample->potassium * 1000.0f),
           (long)lroundf(sample->leak * 1000.0f), (long)lroundf(sample->capacitive * 1000.0f),
           (long)lroundf(sample->clamp * 1000.0f));
  }
}

static void run_current_pulse(float amplitude) {
  leds_experiment_reset();
  NeuronState neuron;
  neuron_init(&neuron);
  printf("\r\nCurrent clamp: pulse=%ld nA/cm2, start=10000 us, duration=1000 us\r\n",
         (long)lroundf(amplitude * 1000.0f));
  for (int i = 0; i < 20000; i++) {
    neuron_step_current_clamp(&neuron, 0.0f, 0.0f, 6.3f, 0.01f);
  }
  printf("Settled voltage: %ld uV\r\n", (long)lroundf(neuron.V_m * 1000.0f));
  voltage_trace[0] = neuron.V_m;
  store_led_sample(0U, &neuron, false);
  float peak = neuron.V_m;
  uint32_t spike_count = 0U;
  bool pending_spike = false;
  for (int i = 0; i < 5000; i++) {
    float t_ms = (float)i / 100.0f;
    float J_cmd = current_pulse(t_ms, amplitude);
    float previous_voltage = neuron.V_m;
    neuron_step_current_clamp(&neuron, J_cmd, 0.0f, 6.3f, 0.01f);
    if (previous_voltage < 0.0f && neuron.V_m >= 0.0f) {
      spike_count++;
      pending_spike = true;
    }
    voltage_trace[i + 1] = neuron.V_m;
    if ((i + 1) % 10 == 0) {
      store_led_sample((uint32_t)(i + 1) / 10U, &neuron, pending_spike);
      pending_spike = false;
    }
    if (neuron.V_m > peak) peak = neuron.V_m;
  }
  printf("Detected spikes: %lu\r\n", (unsigned long)spike_count);
  replay_led_trace(false);
  print_voltage_trace(amplitude);
  printf("Peak voltage: %ld uV\r\n", (long)lroundf(peak * 1000.0f));
}

static void run_voltage_step(float V_step) {
  leds_experiment_reset();
  const float V_hold = -65.0f;
  NeuronState neuron;
  neuron_init(&neuron);
  printf("\r\nVoltage clamp: hold=-65000 uV, step=%ld uV, start=10000 us, rise=100 us\r\n",
         (long)lroundf(V_step * 1000.0f));
  for (int i = 0; i < 20000; i++) {
    neuron_hold_voltage(&neuron, V_hold, 6.3f, 0.01f);
  }
  for (uint32_t i = 0; i <= 5000; i++) {
    float t_ms = (float)i / 100.0f;
    float V_cmd = voltage_step(t_ms, V_hold, V_step);
    neuron.V_m = V_cmd;
    voltage_trace[i] = V_cmd;
    if (i % 10U == 0U) {
      store_led_sample(i / 10U, &neuron, false);
      VoltageClampSample *sample = &clamp_trace[i / 10U];
      float rate = voltage_step_rate(t_ms, V_hold, V_step);
      sample->voltage = neuron.V_m;
      sample->sodium = neuron_j_na(&neuron);
      sample->potassium = neuron_j_k(&neuron);
      sample->leak = neuron_j_l(&neuron);
      sample->clamp = neuron_clamp_current(&neuron, rate, 0.0f);
      sample->capacitive = sample->clamp - neuron_clamp_current(&neuron, 0.0f, 0.0f);
    }
    if (i < 5000U) {
      neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
    }
  }
  replay_led_trace(true);
  print_clamp_trace();
}

static bool update_potentiometer(MenuState *menu) {
  uint32_t raw = 0;
  bool valid = potentiometer_read(&raw);
  uint32_t difference = raw > menu->potentiometer_raw ? raw - menu->potentiometer_raw : menu->potentiometer_raw - raw;
  bool changed = valid != menu->potentiometer_valid || (valid && (difference >= 16U || raw == 0U || raw == 4095U));
  if (valid && raw == menu->potentiometer_raw && menu->potentiometer_valid) {
    changed = false;
  }
  if (changed) {
    menu->potentiometer_valid = valid;
    if (valid) menu->potentiometer_raw = raw;
  }
  return changed;
}

static void run_selected_experiment(MenuState *menu) {
  if (menu->running_modes.clamp == CURRENT_CLAMP && menu->running_modes.stimulus == SYNAPTIC) {
    run_synaptic_interactive(CURRENT_CLAMP, 0.0f);
    return;
  }
  if (menu->running_modes.stimulus != ELECTRICAL && menu->running_modes.stimulus != SYNAPTIC) {
    printf("\r\nThis experiment is not implemented yet.\r\n");
    return;
  }
  uint32_t raw = 0;
  menu->potentiometer_valid = potentiometer_read(&raw);
  if (!menu->potentiometer_valid) {
    printf("\r\nADC read failed; experiment was not started.\r\n");
    return;
  }
  menu->potentiometer_raw = raw;
  if (menu->running_modes.stimulus == SYNAPTIC) {
    run_synaptic_interactive(VOLTAGE_CLAMP, potentiometer_voltage(raw));
    return;
  }
  if (menu->running_modes.clamp == CURRENT_CLAMP) {
    run_current_pulse(potentiometer_current(raw));
  } else if (menu->running_modes.clamp == VOLTAGE_CLAMP) {
    run_voltage_step(potentiometer_voltage(raw));
  }
}

static void run_synaptic_validation(void) {
  printf("\r\nTEST 1: E1\r\n");
  run_synaptic_test(TOUCH_E1_MASK);
  printf("\r\nTEST 2: E1 + E2\r\n");
  run_synaptic_test(TOUCH_E1_MASK | TOUCH_E2_MASK);
  printf("\r\nTEST 3: E1 + E2 + I\r\n");
  run_synaptic_test(TOUCH_E1_MASK | TOUCH_E2_MASK | TOUCH_I_MASK);
}

static void print_synaptic_trace(Clamp clamp) {
  printf("t_sim_us,t_wall_ms,V_m_uV,J_E1_nA_cm2,J_E2_nA_cm2,J_I_nA_cm2,J_syn_nA_cm2");
  if (clamp == VOLTAGE_CLAMP) printf(",J_clamp_nA_cm2");
  printf(",press_mask\r\n");
  for (uint32_t i = 0; i <= 500; i++) {
    const SynapticSample *sample = &synaptic_trace[i];
    float total = sample->e1_current + sample->e2_current + sample->i_current;
    printf("%lu,%lu,%ld,%ld,%ld,%ld,%ld", (unsigned long)(i * 100U), (unsigned long)sample->wall_ms,
           (long)lroundf(voltage_trace[i * 10U] * 1000.0f), (long)lroundf(sample->e1_current * 1000.0f),
           (long)lroundf(sample->e2_current * 1000.0f), (long)lroundf(sample->i_current * 1000.0f),
           (long)lroundf(total * 1000.0f));
    if (clamp == VOLTAGE_CLAMP) printf(",%ld", (long)lroundf(sample->clamp_current * 1000.0f));
    printf(",%u\r\n", (unsigned int)sample->presses);
  }
}

static void run_synaptic_interactive(Clamp clamp, float V_cmd) {
  leds_experiment_reset();
  NeuronState neuron;
  neuron_init(&neuron);
  SynapseState synE1, synE2, synI;
  synapse_init(&synE1);
  synapse_init(&synE2);
  synapse_init(&synI);
  printf("\r\nPreparing interactive %s...\r\n", clamp == CURRENT_CLAMP ? "current clamp" : "voltage clamp");
  for (int i = 0; i < 20000; i++) {
    if (clamp == CURRENT_CLAMP) {
      neuron_step_current_clamp(&neuron, 0.0f, 0.0f, 6.3f, 0.01f);
    } else {
      neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
    }
  }
  voltage_trace[0] = neuron.V_m;
  if (clamp == CURRENT_CLAMP) {
    printf("Electrode current: 0 uA/cm2.\r\n");
  } else {
    printf("Holding voltage: %ld uV; synaptic inputs change clamp current.\r\n", (long)lroundf(V_cmd * 1000.0f));
  }
  printf("Target: 5 s real = 50 ms simulated (100x slower).\r\n");
  printf("READY: touch E1/E2 for excitation, I for inhibition. Recording now.\r\n");
  uint8_t previous_levels = touch_read_levels();
  uint32_t event_count[3] = {0U, 0U, 0U};
  uint32_t spikes = 0U;
  uint32_t late_batches = 0U;
  float peak = neuron.V_m;
  const TickType_t period = pdMS_TO_TICKS(10);
  TickType_t started = xTaskGetTickCount();
  TickType_t wake = started;
  for (uint32_t batch = 0; batch < 500U; batch++) {
    uint8_t levels = touch_read_levels();
    uint8_t presses = touch_new_presses(levels, previous_levels);
    previous_levels = levels;
    if (presses & TOUCH_E1_MASK) {
      synapse_trigger(&synE1, 0.1f);
      event_count[0]++;
    }
    if (presses & TOUCH_E2_MASK) {
      synapse_trigger(&synE2, 0.1f);
      event_count[1]++;
    }
    if (presses & TOUCH_I_MASK) {
      synapse_trigger(&synI, 0.4f);
      event_count[2]++;
    }
    SynapticSample *sample = &synaptic_trace[batch];
    sample->wall_ms = (uint32_t)((TickType_t)(xTaskGetTickCount() - started) * portTICK_PERIOD_MS);
    sample->e1_current = synapse_current(synE1.g, SYNAPSE_E1, neuron.V_m);
    sample->e2_current = synapse_current(synE2.g, SYNAPSE_E2, neuron.V_m);
    sample->i_current = synapse_current(synI.g, SYNAPSE_I, neuron.V_m);
    sample->clamp_current =
        clamp == VOLTAGE_CLAMP
            ? neuron_clamp_current(&neuron, 0.0f, sample->e1_current + sample->e2_current + sample->i_current)
            : 0.0f;
    sample->presses = presses;
    bool batch_spike = false;
    for (uint32_t substep = 0; substep < 10U; substep++) {
      float J_syn = synapse_current(synE1.g, SYNAPSE_E1, neuron.V_m) +
                    synapse_current(synE2.g, SYNAPSE_E2, neuron.V_m) + synapse_current(synI.g, SYNAPSE_I, neuron.V_m);
      float previous_voltage = neuron.V_m;
      if (clamp == CURRENT_CLAMP) {
        neuron_step_current_clamp(&neuron, 0.0f, J_syn, 6.3f, 0.01f);
      } else {
        neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
      }
      synapse_step(&synE1, 1.0f, 0.01f);
      synapse_step(&synE2, 1.0f, 0.01f);
      synapse_step(&synI, 2.0f, 0.01f);
      voltage_trace[batch * 10U + substep + 1U] = neuron.V_m;
      if (neuron.V_m > peak) peak = neuron.V_m;
      if (clamp == CURRENT_CLAMP && previous_voltage < 0.0f && neuron.V_m >= 0.0f) {
        spikes++;
        batch_spike = true;
      }
    }
    leds_experiment_update(leds_channel_pattern(neuron_g_na(&neuron), neuron_g_k(&neuron)), batch_spike,
                           clamp == VOLTAGE_CLAMP, led_time_ms());
    if (xTaskDelayUntil(&wake, period) == pdFALSE) {
      late_batches++;
      wake = xTaskGetTickCount();
    }
  }
  TickType_t captured_ticks = xTaskGetTickCount() - started;
  SynapticSample *last = &synaptic_trace[500];
  last->wall_ms = (uint32_t)(captured_ticks * portTICK_PERIOD_MS);
  last->e1_current = synapse_current(synE1.g, SYNAPSE_E1, neuron.V_m);
  last->e2_current = synapse_current(synE2.g, SYNAPSE_E2, neuron.V_m);
  last->i_current = synapse_current(synI.g, SYNAPSE_I, neuron.V_m);
  last->clamp_current = clamp == VOLTAGE_CLAMP
                            ? neuron_clamp_current(&neuron, 0.0f, last->e1_current + last->e2_current + last->i_current)
                            : 0.0f;
  last->presses = 0U;
  finish_led_animation(leds_channel_pattern(neuron_g_na(&neuron), neuron_g_k(&neuron)), clamp == VOLTAGE_CLAMP);
  printf("Recording complete: simulated=50000 us, real=%lu ms, late_batches=%lu\r\n",
         (unsigned long)(captured_ticks * portTICK_PERIOD_MS), (unsigned long)late_batches);
  printf("Touch events: E1=%lu E2=%lu I=%lu\r\n", (unsigned long)event_count[0], (unsigned long)event_count[1],
         (unsigned long)event_count[2]);
  if (clamp == CURRENT_CLAMP) {
    printf("Detected spikes: %lu; peak voltage: %ld uV\r\n", (unsigned long)spikes, (long)lroundf(peak * 1000.0f));
  } else {
    printf("Voltage held: %ld uV; soma firing indicator off.\r\n", (long)lroundf(V_cmd * 1000.0f));
  }
  print_synaptic_trace(clamp);
}

static void print_touch_levels(uint8_t levels) {
  printf("Touch levels: E1(PA0)=%u E2(PA8)=%u I(PA1)=%u\r\n", (unsigned int)((levels & TOUCH_E1_MASK) != 0U),
         (unsigned int)((levels & TOUCH_E2_MASK) != 0U), (unsigned int)((levels & TOUCH_I_MASK) != 0U));
}

static void run_synaptic_test(uint8_t inputs) {
  leds_experiment_reset();
  NeuronState neuron;
  // starting voltage and gate values
  neuron_init(&neuron);
  printf("\r\nCurrent clamp: synaptic test\r\n");
  // let the neuron evolve with zero electrode current and zero synaptic current
  // until it approaches its resting equilibrium
  for (int i = 0; i < 20000; i++) {
    neuron_step_current_clamp(&neuron, 0.0f, 0.0f, 6.3f, 0.01f);
  }
  printf("Settled voltage: %ld uV\r\n", (long)lroundf(neuron.V_m * 1000.0f));
  voltage_trace[0] = neuron.V_m;
  store_led_sample(0U, &neuron, false);
  bool pending_spike = false;

  // create synapse variables
  SynapseState synE1;
  SynapseState synE2;
  SynapseState synI;

  synapse_init(&synE1);
  synapse_init(&synE2);
  synapse_init(&synI);

  for (int i = 0; i < 5000; i++) {
    if (i == 1000) {
      if (inputs & TOUCH_E1_MASK) {
        synapse_trigger(&synE1, 0.1f);
      }
      if (inputs & TOUCH_E2_MASK) {
        synapse_trigger(&synE2, 0.1f);
      }
      if (inputs & TOUCH_I_MASK) {
        synapse_trigger(&synI, 0.4f);
      }
    }

    float J_syn = synapse_current(synE1.g, SYNAPSE_E1, neuron.V_m) + synapse_current(synE2.g, SYNAPSE_E2, neuron.V_m) +
                  synapse_current(synI.g, SYNAPSE_I, neuron.V_m);
    float previous_voltage = neuron.V_m;
    neuron_step_current_clamp(&neuron, 0.0f, J_syn, 6.3f, 0.01f);
    if (previous_voltage < 0.0f && neuron.V_m >= 0.0f) pending_spike = true;
    synapse_step(&synE1, 1.0f, 0.01f);
    synapse_step(&synE2, 1.0f, 0.01f);
    synapse_step(&synI, 2.0f, 0.01f);
    voltage_trace[i + 1] = neuron.V_m;
    if ((i + 1) % 10 == 0) {
      store_led_sample((uint32_t)(i + 1) / 10U, &neuron, pending_spike);
      pending_spike = false;
    }
  }
  replay_led_trace(false);
  print_voltage_trace(0.0f);
}

void task1_entry(void *args) {
  UNUSED(args);
  tband_freertos_scheduler_started();
  leds_init();
  touch_init();
  MenuState menu;
  menu_init(&menu);
  update_potentiometer(&menu);
  menu_print(&menu);
  uint8_t previous_touch = touch_read_levels();
  print_touch_levels(previous_touch);
  TickType_t last_potentiometer = xTaskGetTickCount();
  GPIO_PinState previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
  GPIO_PinState previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
  GPIO_PinState previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
  GPIO_PinState previous_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
  GPIO_PinState previous_left = HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin);
  while (1) {
    uint8_t current_touch = touch_read_levels();
    uint8_t pressed = touch_new_presses(current_touch, previous_touch);
    if (pressed & TOUCH_E1_MASK) {
      printf("E1 pressed\r\n");
    }

    if (pressed & TOUCH_E2_MASK) {
      printf("E2 pressed\r\n");
    }

    if (pressed & TOUCH_I_MASK) {
      printf("I pressed\r\n");
    }
    previous_touch = current_touch;
    TickType_t now = xTaskGetTickCount();
    if ((TickType_t)(now - last_potentiometer) >= pdMS_TO_TICKS(100)) {
      last_potentiometer = now;
      if (update_potentiometer(&menu) && menu.screen == SHOW_SELECTION) {
        menu_print(&menu);
      }
    }
    GPIO_PinState current_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
    GPIO_PinState current_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
    GPIO_PinState current_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
    GPIO_PinState current_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
    GPIO_PinState current_left = HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin);
    if (previous_enter == GPIO_PIN_SET && current_enter == GPIO_PIN_RESET) {
      menu_enter(&menu);
      menu_print(&menu);
    }
    if (previous_up == GPIO_PIN_SET && current_up == GPIO_PIN_RESET) {
      menu_up(&menu);
      menu_print(&menu);
    }
    if (previous_down == GPIO_PIN_SET && current_down == GPIO_PIN_RESET) {
      menu_down(&menu);
      menu_print(&menu);
    }
    previous_enter = current_enter;
    previous_up = current_up;
    previous_down = current_down;
    bool right_pressed = previous_right == GPIO_PIN_SET && current_right == GPIO_PIN_RESET;
    bool left_pressed = previous_left == GPIO_PIN_SET && current_left == GPIO_PIN_RESET;
    bool synaptic_current_clamp = menu.running_modes.clamp == CURRENT_CLAMP && menu.running_modes.stimulus == SYNAPTIC;
    if (menu.screen == SHOW_SELECTION && (right_pressed || (left_pressed && synaptic_current_clamp))) {
      if (right_pressed)
        run_selected_experiment(&menu);
      else
        run_synaptic_validation();
      menu_print(&menu);
      previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
      previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
      previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
      current_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
      current_left = HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin);
      previous_touch = touch_read_levels();
    }
    previous_right = current_right;
    previous_left = current_left;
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
