/**
 * @file application.c
 * @brief Run the neuron experiments, handle controls and print UART results.
 * @author Philipp Schilk, 2024
 * @author Eve Marceaum, 2026 (adaptations)
 */

#include "application.h"
#include "imu.h"
#include "leds.h"
#include "live_stream.h"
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
// static buffers (keep traces off the task stack)
static float voltage_trace[5001];
static void run_synaptic_test(uint8_t inputs);
static void run_synaptic_interactive(Clamp clamp, float V_cmd);
static void run_synaptic_continuous(Clamp clamp, float V_cmd);

// voltage-clamp sample (voltage + ionic currents)
typedef struct {
  float voltage;
  float sodium;
  float potassium;
  float leak;
  float capacitive;
  float clamp;
} VoltageClampSample;

static VoltageClampSample clamp_trace[501];

// synaptic sample (real time + currents + touch/led masks)
typedef struct {
  uint32_t wall_ms; // elapsed ms
  float e1_current;
  float e2_current;
  float i_current;
  float clamp_current;
  uint8_t presses; // press mask
  uint16_t led_pattern; // led mask
} SynapticSample;

static SynapticSample synaptic_trace[501];

// led replay sample (conductance levels + spike + output pattern)
typedef struct {
  uint16_t activity;
  bool spike;
  uint16_t pattern;
} LedSample;

static LedSample led_trace[501];

// Return the current RTOS time in real milliseconds.
static uint32_t led_time_ms(void) { return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS); }

// Store conductance LED levels/ spike event (replay)
static void store_led_sample(uint32_t index, const NeuronState *neuron, bool spike) {
  led_trace[index].activity = leds_channel_pattern(neuron_g_na(neuron), neuron_g_k(neuron));
  led_trace[index].spike = spike;
}

// Finish any active soma/axon animation then leds off
static void finish_led_animation(uint16_t activity, bool voltage_clamp) {
  // finish the display only (no neuron step)
  while (leds_animation_active(led_time_ms())) {
    leds_experiment_update(activity, false, voltage_clamp, led_time_ms());
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  leds_experiment_reset();
}

// Replay 50ms simulated on the leds (100x slowdown)
static void replay_led_trace(bool voltage_clamp) {
  printf("LED replay: 50 ms simulated at 100x slowdown; axon sequence is illustrative.\r\n");
  leds_experiment_reset();
  TickType_t wake = xTaskGetTickCount();
  // one led sample every 10 real ms (100x slowdown)
  for (uint32_t i = 0; i <= 500U; i++) {
    leds_experiment_update(led_trace[i].activity, led_trace[i].spike, voltage_clamp, led_time_ms());
    // save the actual outputs for viewer replay
    led_trace[i].pattern = leds_current_pattern();
    if (i < 500U && xTaskDelayUntil(&wake, pdMS_TO_TICKS(10)) == pdFALSE) {
      // reset timing if a deadline was missed
      wake = xTaskGetTickCount();
    }
  }
  finish_led_animation(led_trace[500].activity, voltage_clamp);
}

// Return the selected current amplitude from 10 to 11 simulated ms.
static float current_pulse(float t_ms, float amplitude) { // Simulation time and injected current density
  if (t_ms >= 10.0f && t_ms < 11.0f) {
    return amplitude; // return current density in uA/cm2
  }
  return 0.0f; //  zero outside the pulse
}

// voltage command voltage (0.1 ms ramp starting at 10 ms)
// t_ms = simulation time
// V_hold = holding voltage
// V_step = target voltage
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

// Return the command slope during the finite voltage transition.
static float voltage_step_rate(float t_ms, float V_hold, float V_step) {
  if (t_ms >= 10.0f && t_ms < 10.1f) {
    return (V_step - V_hold) / 0.1f;
  }
  return 0.0f;
}

// print voltage, injected current and recorded LED masks
static void print_voltage_trace(float amplitude) {
  printf("t_us,V_m_uV,J_cmd_nA_cm2,led_mask\r\n");
  // export every tenth voltage sample (100 us apart)
  for (uint32_t i = 0; i <= 5000; i += 10) {
    float t_ms = (float)i / 100.0f;
    printf("%lu,%ld,%ld,%u\r\n", (unsigned long)(i * 10U), (long)lroundf(voltage_trace[i] * 1000.0f),
           (long)lroundf(current_pulse(t_ms, amplitude) * 1000.0f), (unsigned int)led_trace[i / 10U].pattern);
  }
}

// print the recorded voltage-clamp trace, LED masks,
// incl. sodium, potassium, leak, capacitive and clamp currents.
static void print_clamp_trace(void) {
  printf("t_us,V_m_uV,J_Na_nA_cm2,J_K_nA_cm2,J_L_nA_cm2,J_C_nA_cm2,J_clamp_nA_cm2,led_mask\r\n");
  for (uint32_t i = 0; i < 501; i++) {
    const VoltageClampSample *sample = &clamp_trace[i];
    printf("%lu,%ld,%ld,%ld,%ld,%ld,%ld,%u\r\n", (unsigned long)(i * 100U), (long)lroundf(sample->voltage * 1000.0f),
           (long)lroundf(sample->sodium * 1000.0f), (long)lroundf(sample->potassium * 1000.0f),
           (long)lroundf(sample->leak * 1000.0f), (long)lroundf(sample->capacitive * 1000.0f),
           (long)lroundf(sample->clamp * 1000.0f), (unsigned int)led_trace[i].pattern);
  }
}

// settle the neuron + apply a 1ms current pulse + record 50 ms.
// Count spikes + replay the LEDs, then send the stored trace through UART.
static void run_current_pulse(float amplitude) {
  // reset leds + initialise the neuron
  leds_experiment_reset();
  NeuronState neuron;
  neuron_init(&neuron);
  printf("\r\nCurrent clamp: pulse=%ld nA/cm2, start=10000 us, duration=1000 us\r\n",
         (long)lroundf(amplitude * 1000.0f));

  // settle for 200 ms (no input)
  for (int i = 0; i < 20000; i++) {
    neuron_step_current_clamp(&neuron, 0.0f, 0.0f, 6.3f, 0.01f);
  }
  printf("Settled voltage: %ld uV\r\n", (long)lroundf(neuron.V_m * 1000.0f));

  // store the initial voltage + led state
  voltage_trace[0] = neuron.V_m;
  store_led_sample(0U, &neuron, false);
  float peak = neuron.V_m;
  uint32_t spike_count = 0U;
  bool pending_spike = false;

  // simulate 50 ms (step = 0.01 ms)
  for (int i = 0; i < 5000; i++) {
    float t_ms = (float)i / 100.0f;
    // 1 ms pulse (10 to 11 ms)
    float J_cmd = current_pulse(t_ms, amplitude);
    float previous_voltage = neuron.V_m;
    neuron_step_current_clamp(&neuron, J_cmd, 0.0f, 6.3f, 0.01f);

    // count a spike when voltage crosses zero upwards
    if (previous_voltage < 0.0f && neuron.V_m >= 0.0f) {
      spike_count++;
      pending_spike = true;
    }
    voltage_trace[i + 1] = neuron.V_m;

    // led sample every 10 steps (keep spikes between samples)
    if ((i + 1) % 10 == 0) {
      store_led_sample((uint32_t)(i + 1) / 10U, &neuron, pending_spike);
      pending_spike = false;
    }
    if (neuron.V_m > peak) peak = neuron.V_m;
  }

  // report + led replay + uart trace
  printf("Detected spikes: %lu\r\n", (unsigned long)spike_count);
  replay_led_trace(false);
  print_voltage_trace(amplitude);
  printf("Peak voltage: %ld uV\r\n", (long)lroundf(peak * 1000.0f));
}

// run voltage-clamp step from -65 mV to selected target with POTI
// Use 0.1 ms ramp and record 50 ms, then replay leds and export currents
// V_step Target command voltage in mV.
static void run_voltage_step(float V_step) {
  // reset + initialise
  leds_experiment_reset();
  const float V_hold = -65.0f;
  NeuronState neuron;
  neuron_init(&neuron);
  printf("\r\nVoltage clamp: hold=-65000 uV, step=%ld uV, start=10000 us, rise=100 us\r\n",
         (long)lroundf(V_step * 1000.0f));
  // gates settle for 200ms simulated while holding voltage @ -65 mV.
  for (int i = 0; i < 20000; i++) {
    neuron_hold_voltage(&neuron, V_hold, 6.3f, 0.01f);
  }
  // record 50 simulated ms
  for (uint32_t i = 0; i <= 5000; i++) {
    float t_ms = (float)i / 100.0f;
    float V_cmd = voltage_step(t_ms, V_hold, V_step);
    neuron.V_m = V_cmd;
    voltage_trace[i] = V_cmd;

    // Impose command holding votage then a 0.1ms ramp start @10ms
    if (i % 10U == 0U) {
      store_led_sample(i / 10U, &neuron, false);
      VoltageClampSample *sample = &clamp_trace[i / 10U];
      // command slope not zero only during ramp
      float rate = voltage_step_rate(t_ms, V_hold, V_step);
      sample->voltage = neuron.V_m;
      sample->sodium = neuron_j_na(&neuron);
      sample->potassium = neuron_j_k(&neuron);
      sample->leak = neuron_j_l(&neuron);
      sample->clamp = neuron_clamp_current(&neuron, rate, 0.0f);
      // iolate capacitive current by subtracting the zero-slope result.
      sample->capacitive = sample->clamp - neuron_clamp_current(&neuron, 0.0f, 0.0f);
    }
    // advance the gates by 0.01 ms at the imposed voltage (except after the final sample)
    if (i < 5000U) {
      neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
    }
  }
  replay_led_trace(true);
  print_clamp_trace();
}

// Read the pot and update its menu value
static bool update_potentiometer(MenuState *menu) {
  uint32_t raw = 0;
  bool valid = potentiometer_read(&raw);
  uint32_t difference = raw > menu->potentiometer_raw ? raw - menu->potentiometer_raw : menu->potentiometer_raw - raw;
  // ignore small changes (except endpoints or adc errors)
  bool changed = valid != menu->potentiometer_valid || (valid && (difference >= 16U || raw == 0U || raw == 4095U));
  // same reading (no menu update)
  if (valid && raw == menu->potentiometer_raw && menu->potentiometer_valid) {
    changed = false;
  }
  if (changed) {
    menu->potentiometer_valid = valid;
    if (valid) menu->potentiometer_raw = raw;
  }
  return changed;
}

// run the confirmed clamp/stimulus combination
static void run_selected_experiment(MenuState *menu) {
  // continuous mode (read holding voltage once if needed)
  if (menu->running_modes.stimulus == SYNAPTIC_LIVE) {
    float command = 0.0f;
    if (menu->running_modes.clamp == VOLTAGE_CLAMP) {
      uint32_t raw = 0U;
      menu->potentiometer_valid = potentiometer_read(&raw);
      if (!menu->potentiometer_valid) {
        printf("\r\nADC read failed; experiment was not started.\r\n");
        return;
      }
      menu->potentiometer_raw = raw;
      command = potentiometer_voltage(raw);
    }
    run_synaptic_continuous(menu->running_modes.clamp, command);
    return;
  }
  // synaptic current clamp (electrode current = zero)
  if (menu->running_modes.clamp == CURRENT_CLAMP && menu->running_modes.stimulus == SYNAPTIC) {
    run_synaptic_interactive(CURRENT_CLAMP, 0.0f);
    return;
  }
  if (menu->running_modes.stimulus != ELECTRICAL && menu->running_modes.stimulus != SYNAPTIC) {
    printf("\r\nThis experiment is not implemented yet.\r\n");
    return;
  }
  // other modes need the potentiometer
  uint32_t raw = 0;
  menu->potentiometer_valid = potentiometer_read(&raw);
  if (!menu->potentiometer_valid) {
    printf("\r\nADC read failed; experiment was not started.\r\n");
    return;
  }
  menu->potentiometer_raw = raw;
  // synaptic voltage clamp (constant holding voltage)
  if (menu->running_modes.stimulus == SYNAPTIC) {
    run_synaptic_interactive(VOLTAGE_CLAMP, potentiometer_voltage(raw));
    return;
  }
  // electrode protocol (current pulse or voltage step)
  if (menu->running_modes.clamp == CURRENT_CLAMP) {
    run_current_pulse(potentiometer_current(raw));
  } else if (menu->running_modes.clamp == VOLTAGE_CLAMP) {
    run_voltage_step(potentiometer_voltage(raw));
  }
}

// three automatic comparisons: E1, E1+E2, then E1+E2+I
static void run_synaptic_validation(void) {
  // generated events (no physical touch needed)
  printf("\r\nTEST 1: E1\r\n");
  run_synaptic_test(TOUCH_E1_MASK);
  printf("\r\nTEST 2: E1 + E2\r\n");
  run_synaptic_test(TOUCH_E1_MASK | TOUCH_E2_MASK);
  printf("\r\nTEST 3: E1 + E2 + I\r\n");
  run_synaptic_test(TOUCH_E1_MASK | TOUCH_E2_MASK | TOUCH_I_MASK);
}

// print the recorded synaptic currents, voltage, touches and leds masks.
static void print_synaptic_trace(Clamp clamp) {
  printf("t_sim_us,t_wall_ms,V_m_uV,J_E1_nA_cm2,J_E2_nA_cm2,J_I_nA_cm2,J_syn_nA_cm2");
  // extra current column for voltage clamp
  if (clamp == VOLTAGE_CLAMP) printf(",J_clamp_nA_cm2");
  printf(",press_mask,led_mask\r\n");
  // simulation time + real time (kept separately)
  for (uint32_t i = 0; i <= 500; i++) {
    const SynapticSample *sample = &synaptic_trace[i];
    float total = sample->e1_current + sample->e2_current + sample->i_current;
    printf("%lu,%lu,%ld,%ld,%ld,%ld,%ld", (unsigned long)(i * 100U), (unsigned long)sample->wall_ms,
           (long)lroundf(voltage_trace[i * 10U] * 1000.0f), (long)lroundf(sample->e1_current * 1000.0f),
           (long)lroundf(sample->e2_current * 1000.0f), (long)lroundf(sample->i_current * 1000.0f),
           (long)lroundf(total * 1000.0f));
    if (clamp == VOLTAGE_CLAMP) printf(",%ld", (long)lroundf(sample->clamp_current * 1000.0f));
    printf(",%u,%u\r\n", (unsigned int)sample->presses, (unsigned int)sample->led_pattern);
  }
}

// record touch inputs (5 real seconds, 100x slowdown)
static void run_synaptic_interactive(Clamp clamp, float V_cmd) {
  // reset neuron + synapses + leds
  leds_experiment_reset();
  NeuronState neuron;
  neuron_init(&neuron);
  SynapseState synE1, synE2, synI;
  synapse_init(&synE1);
  synapse_init(&synE2);
  synapse_init(&synI);
  printf("\r\nPreparing interactive %s...\r\n", clamp == CURRENT_CLAMP ? "current clamp" : "voltage clamp");
  // settle for 200 simulated ms (chosen clamp)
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
  // read initial touch levels (held pads are not new events)
  uint8_t previous_levels = touch_read_levels();
  uint32_t event_count[3] = {0U, 0U, 0U};
  uint32_t spikes = 0U;
  uint32_t late_batches = 0U;
  float peak = neuron.V_m;
  const TickType_t period = pdMS_TO_TICKS(10);
  TickType_t started = xTaskGetTickCount();
  TickType_t wake = started;
  // 500 batches (5 real seconds = 50 simulated ms)
  for (uint32_t batch = 0; batch < 500U; batch++) {
    // new touches only (release before touching again)
    uint8_t levels = touch_read_levels();
    uint8_t presses = touch_new_presses(levels, previous_levels);
    previous_levels = levels;
    // trigger the selected synapses + count events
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
    // store currents + events before advancing the model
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
    sample->led_pattern = leds_current_pattern();
    // ten steps of 0.01 ms per batch
    bool batch_spike = false;
    for (uint32_t substep = 0; substep < 10U; substep++) {
      float J_syn = synapse_current(synE1.g, SYNAPSE_E1, neuron.V_m) +
                    synapse_current(synE2.g, SYNAPSE_E2, neuron.V_m) + synapse_current(synI.g, SYNAPSE_I, neuron.V_m);
      float previous_voltage = neuron.V_m;
      // calculate voltage or impose it (chosen clamp)
      if (clamp == CURRENT_CLAMP) {
        neuron_step_current_clamp(&neuron, 0.0f, J_syn, 6.3f, 0.01f);
      } else {
        neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
      }
      // advance the synapses (excitation faster than inhibition)
      synapse_step(&synE1, 1.0f, 0.01f);
      synapse_step(&synE2, 1.0f, 0.01f);
      synapse_step(&synI, 2.0f, 0.01f);
      voltage_trace[batch * 10U + substep + 1U] = neuron.V_m;
      if (neuron.V_m > peak) peak = neuron.V_m;
      // count spikes only in current clamp
      if (clamp == CURRENT_CLAMP && previous_voltage < 0.0f && neuron.V_m >= 0.0f) {
        spikes++;
        batch_spike = true;
      }
    }
    // show conductance levels + any spike in this batch
    leds_experiment_update(leds_channel_pattern(neuron_g_na(&neuron), neuron_g_k(&neuron)), batch_spike,
                           clamp == VOLTAGE_CLAMP, led_time_ms());
    // keep the 10 ms real interval (count missed deadlines)
    if (xTaskDelayUntil(&wake, period) == pdFALSE) {
      late_batches++;
      wake = xTaskGetTickCount();
    }
  }
  // store the final sample (50 simulated ms)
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
  last->led_pattern = leds_current_pattern();
  // finish led animation + print buffered results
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

// format + try to send one live sample
static bool send_live_sample(Clamp clamp, const NeuronState *neuron, const SynapseState *e1, const SynapseState *e2,
                             const SynapseState *inh, uint32_t steps, uint32_t wall_ms, uint32_t spikes,
                             uint8_t presses) {
  static char line[256];
  // calculate each synaptic current + total
  float j_e1 = synapse_current(e1->g, SYNAPSE_E1, neuron->V_m);
  float j_e2 = synapse_current(e2->g, SYNAPSE_E2, neuron->V_m);
  float j_i = synapse_current(inh->g, SYNAPSE_I, neuron->V_m);
  float j_syn = j_e1 + j_e2 + j_i;
  // electrode current (zero or clamp compensation)
  float command = clamp == VOLTAGE_CLAMP ? neuron_clamp_current(neuron, 0.0f, j_syn) : 0.0f;
  // uart units (microseconds, microvolts, nanoamps per cm2)
  int length = snprintf(line, sizeof(line), "%lu,%lu,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%lu,%u,%u\r\n",
                        (unsigned long)(steps * 10U), (unsigned long)wall_ms, (long)lroundf(neuron->V_m * 1000.0f),
                        (long)lroundf(neuron_j_na(neuron) * 1000.0f), (long)lroundf(neuron_j_k(neuron) * 1000.0f),
                        (long)lroundf(neuron_j_l(neuron) * 1000.0f), (long)lroundf(j_e1 * 1000.0f),
                        (long)lroundf(j_e2 * 1000.0f), (long)lroundf(j_i * 1000.0f), (long)lroundf(j_syn * 1000.0f),
                        (long)lroundf(command * 1000.0f), (unsigned long)spikes, (unsigned int)presses,
                        (unsigned int)leds_current_pattern());
  // send only if the row fits and uart is ready
  return length > 0 && (size_t)length < sizeof(line) && live_stream_send(line, (uint16_t)length);
}

// continuous touch input + live plots (300x, stop with right)
static void run_synaptic_continuous(Clamp clamp, float V_cmd) {
  // reset neuron + synapses + leds
  leds_experiment_reset();
  NeuronState neuron;
  neuron_init(&neuron);
  SynapseState e1, e2, inh;
  synapse_init(&e1);
  synapse_init(&e2);
  synapse_init(&inh);
  printf("\r\nLIVE BEGIN: %s; slowdown=300\r\n", clamp == CURRENT_CLAMP ? "current clamp" : "voltage clamp");
  // settle before starting the live clock (200 simulated ms)
  for (uint32_t i = 0; i < 20000U; i++) {
    if (clamp == CURRENT_CLAMP)
      neuron_step_current_clamp(&neuron, 0.0f, 0.0f, 6.3f, 0.01f);
    else
      neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
  }
  if (clamp == CURRENT_CLAMP)
    printf("Electrode current: 0 uA/cm2.\r\n");
  else
    printf("Holding voltage: %ld uV; command frozen until stopped.\r\n", (long)lroundf(V_cmd * 1000.0f));
  printf("Target: 300 ms real = 1 ms simulated; touch polling every 10 ms.\r\n");
  printf("Live controls: release RIGHT, then press RIGHT again to stop; E1/E2/I active.\r\n");
  printf("t_sim_us,t_wall_ms,V_m_uV,J_Na_nA_cm2,J_K_nA_cm2,J_L_nA_cm2,J_E1_nA_cm2,J_E2_nA_cm2,J_I_nA_cm2,J_syn_nA_cm2,%"
         "s,spike_count,press_mask,led_mask\r\n",
         clamp == VOLTAGE_CLAMP ? "J_clamp_nA_cm2" : "J_cmd_nA_cm2");
  // finish blocking prints before live transmission
  fflush(stdout);
  live_stream_begin();
  // initial touch levels + events waiting to be sent
  uint8_t previous_levels = touch_read_levels();
  uint8_t pending_presses = 0U;
  uint32_t events[3] = {0U, 0U, 0U};
  uint32_t steps = 0U, spikes = 0U, skipped = 0U, late = 0U;
  uint32_t last_sent_steps = UINT32_MAX;
  uint32_t phase = 0U;
  TickType_t started = xTaskGetTickCount();
  TickType_t wake = started;
  // separate debounce state for the stop button
  TickType_t button_changed = started;
  bool button_candidate = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin) == GPIO_PIN_RESET;
  bool button_stable = button_candidate;
  // send the initial state
  if (send_live_sample(clamp, &neuron, &e1, &e2, &inh, 0U, 0U, 0U, 0U))
    last_sent_steps = 0U;
  else
    skipped++;
  const char *reason = "button";
  for (;;) {
    // check the stop button every batch
    TickType_t now = xTaskGetTickCount();
    bool reading = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin) == GPIO_PIN_RESET;
    if (reading != button_candidate) {
      button_candidate = reading;
      button_changed = now;
    }
    // accept a change after 30 ms (stop on a new press)
    if ((TickType_t)(now - button_changed) >= pdMS_TO_TICKS(30) && button_stable != button_candidate) {
      button_stable = button_candidate;
      if (button_stable) break;
    }
    // stop before the exported timestamp overflows
    if (steps > UINT32_MAX / 10U - 4U) {
      reason = "timestamp limit";
      break;
    }
    // new touches (keep event bits until a row is sent)
    uint8_t levels = touch_read_levels();
    uint8_t presses = touch_new_presses(levels, previous_levels);
    previous_levels = levels;
    pending_presses |= presses;
    // trigger synapses (touch does not force a spike)
    if (presses & TOUCH_E1_MASK) {
      synapse_trigger(&e1, 0.1f);
      events[0]++;
    }
    if (presses & TOUCH_E2_MASK) {
      synapse_trigger(&e2, 0.1f);
      events[1]++;
    }
    if (presses & TOUCH_I_MASK) {
      synapse_trigger(&inh, 0.4f);
      events[2]++;
    }
    // 3 + 3 + 4 steps per 30 real ms (300x slowdown)
    uint32_t substeps = phase == 2U ? 4U : 3U;
    bool batch_spike = false;
    // sum synaptic currents + advance the model
    for (uint32_t i = 0; i < substeps; i++) {
      float syn = synapse_current(e1.g, SYNAPSE_E1, neuron.V_m) + synapse_current(e2.g, SYNAPSE_E2, neuron.V_m) +
                  synapse_current(inh.g, SYNAPSE_I, neuron.V_m);
      float previous_voltage = neuron.V_m;
      if (clamp == CURRENT_CLAMP)
        neuron_step_current_clamp(&neuron, 0.0f, syn, 6.3f, 0.01f);
      else
        neuron_hold_voltage(&neuron, V_cmd, 6.3f, 0.01f);
      // advance synaptic conductances for the next step
      synapse_step(&e1, 1.0f, 0.01f);
      synapse_step(&e2, 1.0f, 0.01f);
      synapse_step(&inh, 2.0f, 0.01f);
      steps++;
      // keep the spike count at the fine simulation step
      if (clamp == CURRENT_CLAMP && previous_voltage < 0.0f && neuron.V_m >= 0.0f) {
        spikes++;
        batch_spike = true;
      }
    }
    // update physical leds from the calculated state
    leds_experiment_update(leds_channel_pattern(neuron_g_na(&neuron), neuron_g_k(&neuron)), batch_spike,
                           clamp == VOLTAGE_CLAMP, led_time_ms());
    // wait for the next batch (count timing delays)
    if (xTaskDelayUntil(&wake, pdMS_TO_TICKS(10)) == pdFALSE) {
      late++;
      wake = xTaskGetTickCount();
    }
    // one telemetry attempt every three batches
    if (++phase == 3U) {
      phase = 0U;
      uint32_t wall_ms = (uint32_t)((TickType_t)(xTaskGetTickCount() - started) * portTICK_PERIOD_MS);
      if (send_live_sample(clamp, &neuron, &e1, &e2, &inh, steps, wall_ms, spikes, pending_presses)) {
        // clear event bits only after uart accepted the row
        pending_presses = 0U;
        last_sent_steps = steps;
      } else
        skipped++;
    }
  }
  uint32_t captured_ms = (uint32_t)((TickType_t)(xTaskGetTickCount() - started) * portTICK_PERIOD_MS);
  // finish the pending transfer before any blocking prints
  bool drained = live_stream_finish();
  // send the last state if it was not already sent
  if (steps != last_sent_steps) {
    live_stream_begin();
    if (!send_live_sample(clamp, &neuron, &e1, &e2, &inh, steps, captured_ms, spikes, pending_presses)) skipped++;
    if (!live_stream_finish()) drained = false;
  }
  // finish the display only + print the session summary
  finish_led_animation(leds_channel_pattern(neuron_g_na(&neuron), neuron_g_k(&neuron)), clamp == VOLTAGE_CLAMP);
  printf("LIVE END: reason=%s; simulated=%lu us; real=%lu ms; skipped_frames=%lu; late_batches=%lu; spikes=%lu; "
         "tx_complete=%u\r\n",
         reason, (unsigned long)(steps * 10U), (unsigned long)captured_ms, (unsigned long)skipped, (unsigned long)late,
         (unsigned long)spikes, (unsigned int)drained);
  printf("Touch events: E1=%lu E2=%lu I=%lu\r\n", (unsigned long)events[0], (unsigned long)events[1],
         (unsigned long)events[2]);
}

// static void print_touch_levels(uint8_t levels) {
//   printf("Touch levels: E1(PA0)=%u E2(PA8)=%u I(PA1)=%u\r\n", (unsigned int)((levels & TOUCH_E1_MASK) != 0U),
//          (unsigned int)((levels & TOUCH_E2_MASK) != 0U), (unsigned int)((levels & TOUCH_I_MASK) != 0U));
// }

// automatic synaptic test (inputs selected by a mask)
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

  // simulate 50 ms (step = 0.01 ms)
  for (int i = 0; i < 5000; i++) {
    // trigger the selected combination at 10 ms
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

    // sum the three synaptic currents at the current voltage
    float J_syn = synapse_current(synE1.g, SYNAPSE_E1, neuron.V_m) + synapse_current(synE2.g, SYNAPSE_E2, neuron.V_m) +
                  synapse_current(synI.g, SYNAPSE_I, neuron.V_m);
    float previous_voltage = neuron.V_m;
    neuron_step_current_clamp(&neuron, 0.0f, J_syn, 6.3f, 0.01f);
    // keep any spike until the next led sample
    if (previous_voltage < 0.0f && neuron.V_m >= 0.0f) pending_spike = true;
    // advance synapses + store the updated voltage
    synapse_step(&synE1, 1.0f, 0.01f);
    synapse_step(&synE2, 1.0f, 0.01f);
    synapse_step(&synI, 2.0f, 0.01f);
    voltage_trace[i + 1] = neuron.V_m;
    if ((i + 1) % 10 == 0) {
      store_led_sample((uint32_t)(i + 1) / 10U, &neuron, pending_spike);
      pending_spike = false;
    }
  }
  // replay leds + export voltage (electrode current = zero)
  replay_led_trace(false);
  print_voltage_trace(0.0f);
}

// print one comparison row (values scaled by 1000)
static void print_imu_decimal(const char *label, uint32_t a, uint32_t b) {
  printf("| %-25s | %10lu.%03lu | %10lu.%03lu |\r\n", label, (unsigned long)(a / 1000U), (unsigned long)(a % 1000U),
         (unsigned long)(b / 1000U), (unsigned long)(b % 1000U));
}

// imu comparaison report
static void print_imu_report(const ImuReport *report) {
  // reject missing or invalid acquisition results
  if (!report->initialized) {
    printf("IMU initialization failed; neuron controls remain available.\r\n");
    return;
  }
  if (!report->valid) {
    printf("IMU window rejected: SPI/FIFO error, overflow, unexpected data or acquisition timeout.\r\n");
    return;
  }
  // compact output (either detector can report movement)
  if (IMU_DEBUG == 0) {
    if (report->peak >= IMU_PEAK_THRESHOLD || report->mean >= IMU_MEAN_THRESHOLD) {
      printf("IMU: MOVING\r\n");
    } else {
      printf("IMU: STILL\r\n");
    }
    return;
  }
  printf("\r\nIMU #%lu | %lu/%lu samples at %lu Hz | clock=%lu Hz\r\n", (unsigned long)report->sequence,
         (unsigned long)report->count, (unsigned long)IMU_SAMPLE_COUNT, (unsigned long)IMU_SAMPLE_RATE_HZ,
         (unsigned long)report->core_hz);
  printf("Acquisition: %lu ms | Nominal pause: %lu ms\r\n", (unsigned long)report->acquisition_ms,
         (unsigned long)IMU_PAUSE_MS);
  printf("Thresholds (raw counts): A=%lu | B=%lu\r\n", (unsigned long)IMU_PEAK_THRESHOLD,
         (unsigned long)IMU_MEAN_THRESHOLD);
  printf("+---------------------------+----------------+----------------+\r\n");
  printf("| %-25s | %14s | %14s |\r\n", "Measurement", "A: peak", "B: mean");
  printf("+---------------------------+----------------+----------------+\r\n");
  printf("| %-25s | %14lu | %14lu |\r\n", "Change (raw counts)", (unsigned long)report->peak,
         (unsigned long)report->mean);
  printf("| %-25s | %14s | %14s |\r\n", "Decision", report->peak >= IMU_PEAK_THRESHOLD ? "MOVING" : "STILL",
         report->mean >= IMU_MEAN_THRESHOLD ? "MOVING" : "STILL");
  // timing needs valid cycles + clock frequency
  if (report->profiling_available && report->core_hz != 0U) {
    printf("| %-25s | %14lu | %14lu |\r\n", "Cycles", (unsigned long)report->peak_cycles,
           (unsigned long)report->mean_cycles);
    // cycles to nanoseconds (use 64 bits for the multiplication)
    uint32_t time_a_ns = (uint32_t)((uint64_t)report->peak_cycles * 1000000000U / report->core_hz);
    uint32_t time_b_ns = (uint32_t)((uint64_t)report->mean_cycles * 1000000000U / report->core_hz);
    print_imu_decimal("Time (us)", time_a_ns, time_b_ns);
    // assignment model (500 picojoules per cycle)
    uint32_t energy_a_pj = (uint32_t)((uint64_t)report->peak_cycles * 500U);
    uint32_t energy_b_pj = (uint32_t)((uint64_t)report->mean_cycles * 500U);
    printf("| %-25s | %7lu.%06lu | %7lu.%06lu |\r\n", "Processing energy (uJ)", (unsigned long)(energy_a_pj / 1000000U),
           (unsigned long)(energy_a_pj % 1000000U), (unsigned long)(energy_b_pj / 1000000U),
           (unsigned long)(energy_b_pj % 1000000U));
    // show cycle estimates only without neuron-experiment overlap
    if (!report->experiment_active) {
      print_imu_decimal("Active estimate (uJ)", (uint32_t)lroundf(report->power_a.active_energy_uj * 1000.0f),
                        (uint32_t)lroundf(report->power_b.active_energy_uj * 1000.0f));
      print_imu_decimal("Nominal sleep (uJ)", (uint32_t)lroundf(report->power_a.sleep_energy_uj * 1000.0f),
                        (uint32_t)lroundf(report->power_b.sleep_energy_uj * 1000.0f));
      print_imu_decimal("Total estimate (uJ)", (uint32_t)lroundf(report->power_a.total_energy_uj * 1000.0f),
                        (uint32_t)lroundf(report->power_b.total_energy_uj * 1000.0f));
    }
  }
  printf("+---------------------------+----------------+----------------+\r\n");
  // explain missing results (no replacement estimates)
  if (!report->profiling_available || report->core_hz == 0U) {
    printf("IMU profiling unavailable: cycle counter or clock unavailable.\r\n");
  } else if (report->experiment_active) {
    printf("IMU energy comparison skipped during neuron experiment activity.\r\n");
  } else {
    printf("IMU energy model: acquisition + one algorithm + %lu ms nominal sleep.\r\n", (unsigned long)IMU_PAUSE_MS);
  }
}

// check all five buttons (active low)
static bool any_button_pressed(void) {
  return HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin) == GPIO_PIN_RESET ||
         HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin) == GPIO_PIN_RESET ||
         HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin) == GPIO_PIN_RESET ||
         HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin) == GPIO_PIN_RESET ||
         HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin) == GPIO_PIN_RESET;
}

// clear leds + wait for activity
static void wait_for_activity(void) {
  leds_experiment_reset();
  printf("Idle: move the board to wake, or press a button. Motion checks use 2 s windows with 2 s pauses.\r\n");
  // wait for notification, button or touch (imu task keeps running)
  while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50)) == 0U && !any_button_pressed() && touch_read_levels() == 0U) {
  }
  printf("Activity detected: controls awake.\r\n");
}

// main task (menu + neuron experiments + uart)
void task1_entry(void *args) {
  UNUSED(args);
  tband_freertos_scheduler_started();
  // initialise outputs + inputs + menu
  leds_init();
  touch_init();
  MenuState menu;
  menu_init(&menu);
  update_potentiometer(&menu);
  menu_print(&menu);
  // save input levels for edge detection
  uint8_t previous_touch = touch_read_levels();
  // print_touch_levels(previous_touch);
  TickType_t last_potentiometer = xTaskGetTickCount();
  GPIO_PinState previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
  GPIO_PinState previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
  GPIO_PinState previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
  GPIO_PinState previous_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
  GPIO_PinState previous_left = HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin);
  TickType_t last_activity = xTaskGetTickCount();
  bool imu_ready = false;
  while (1) {
    // read the latest imu report (only this task prints it)
    ImuReport imu_report;
    if (imu_task_get_report(&imu_report)) {
      imu_ready = imu_report.initialized && imu_report.valid;
      print_imu_report(&imu_report);
    }
    // motion or an imu error refreshes activity
    if (ulTaskNotifyTake(pdTRUE, 0U) != 0U) last_activity = xTaskGetTickCount();
    // idle only outside experiments and menu editing
    if (imu_ready && menu.screen == SHOW_SELECTION &&
        (TickType_t)(xTaskGetTickCount() - last_activity) >= pdMS_TO_TICKS(IMU_IDLE_MS)) {
      wait_for_activity();
      last_activity = xTaskGetTickCount();
      // refresh input baselines (consume the wake action)
      previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
      previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
      previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
      previous_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
      previous_left = HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin);
      previous_touch = touch_read_levels();
      menu_print(&menu);
      continue;
    }
    // touch feedback outside experiments
    uint8_t current_touch = touch_read_levels();
    if (current_touch != 0U || any_button_pressed()) last_activity = xTaskGetTickCount();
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
    // poll the potentiometer every 100 ms
    if ((TickType_t)(now - last_potentiometer) >= pdMS_TO_TICKS(100)) {
      last_potentiometer = now;
      if (update_potentiometer(&menu) && menu.screen == SHOW_SELECTION) {
        last_activity = xTaskGetTickCount();
        menu_print(&menu);
      }
    }
    // read buttons (falling edges, no full menu debounce)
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
    // right runs the selection (left runs automatic synaptic tests)
    bool right_pressed = previous_right == GPIO_PIN_SET && current_right == GPIO_PIN_RESET;
    bool left_pressed = previous_left == GPIO_PIN_SET && current_left == GPIO_PIN_RESET;
    bool synaptic_current_clamp = menu.running_modes.clamp == CURRENT_CLAMP && menu.running_modes.stimulus == SYNAPTIC;
    if (menu.screen == SHOW_SELECTION && (right_pressed || (left_pressed && synaptic_current_clamp))) {
      // mark experiment overlap for imu energy estimates
      imu_task_experiment(true);
      if (right_pressed)
        run_selected_experiment(&menu);
      else
        run_synaptic_validation();
      imu_task_experiment(false);
      last_activity = xTaskGetTickCount();
      menu_print(&menu);
      // refresh baselines after the experiment
      previous_enter = HAL_GPIO_ReadPin(BTN_ENTER_GPIO_Port, BTN_ENTER_Pin);
      previous_up = HAL_GPIO_ReadPin(BTN_UP_GPIO_Port, BTN_UP_Pin);
      previous_down = HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin);
      current_right = HAL_GPIO_ReadPin(BTN_R_GPIO_Port, BTN_R_Pin);
      current_left = HAL_GPIO_ReadPin(BTN_L_GPIO_Port, BTN_L_Pin);
      previous_touch = touch_read_levels();
    }
    previous_right = current_right;
    previous_left = current_left;
    // yield between control polls (10 ms)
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
  // create the imu task (notifications go to task1)
  if (imu_task_setup(task1) != 0) return 1;

  // Start the FreeRTOS scheduler to allow tasks to run:
  vTaskStartScheduler(); // never returns
  return 0;
}
