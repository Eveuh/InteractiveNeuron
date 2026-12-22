/**
 * @file leds.c
 * @brief shift-register outputs + neuron led animation
 */

#include "leds.h"
#include "hardware_map.h"

static uint16_t current_pattern;
static bool spike_active;
static uint32_t spike_started;

// short pause between shift-register signal changes
static void leds_signal_pause(void) {
  for (volatile uint32_t i = 0; i < 100; i++) {
    __NOP();
  }
}

// shift 16 bits + latch the outputs (unused bits off)
void leds_write(uint16_t pattern) {
  pattern &= (uint16_t)~HW_UNUSED_LED_MASK;
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_RESET);
  // most significant bit first (second chip byte goes first)
  for (int bit = 15; bit >= 0; bit--) {
    GPIO_PinState level = (pattern & (uint16_t)(1UL << bit)) ? GPIO_PIN_SET : GPIO_PIN_RESET;
    HAL_GPIO_WritePin(GPIOA, HW_DATA_PIN, level);
    leds_signal_pause();
    HAL_GPIO_WritePin(GPIOA, HW_CLOCK_PIN, GPIO_PIN_SET);
    leds_signal_pause();
    HAL_GPIO_WritePin(GPIOA, HW_CLOCK_PIN, GPIO_PIN_RESET);
    leds_signal_pause();
  }
  // latch after all bits have been shifted
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_SET);
  leds_signal_pause();
  HAL_GPIO_WritePin(GPIOA, HW_LATCH_PIN, GPIO_PIN_RESET);
  current_pattern = pattern;
}

// configure data/clock/latch + switch leds off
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

// change only the soma bit (keep other leds)
void leds_soma(bool on) {
  uint16_t mask = HW_LED_MASK(HW_SOMA_LED_BIT);
  uint16_t next = on ? (uint16_t)(current_pattern | mask)
                     : (uint16_t)(current_pattern & (uint16_t)~mask);
  leds_write(next);
}

// cancel the animation + switch leds off
void leds_experiment_reset(void) {
  spike_active = false;
  leds_write(0U);
}

// last written output mask
uint16_t leds_current_pattern(void) {
  return current_pattern;
}

// conductance levels to led mask (sodium a-c, potassium d-f)
uint16_t leds_channel_pattern(float g_na, float g_k) {
  uint16_t pattern = 0U;
  // display thresholds (not firing thresholds)
  if (g_na >= 1.0f) pattern |= HW_LED_MASK(HW_LED_A_BIT);
  if (g_na >= 5.0f) pattern |= HW_LED_MASK(HW_LED_B_BIT);
  if (g_na >= 15.0f) pattern |= HW_LED_MASK(HW_LED_C_BIT);
  if (g_k >= 0.5f) pattern |= HW_LED_MASK(HW_LED_D_BIT);
  if (g_k >= 2.0f) pattern |= HW_LED_MASK(HW_LED_E_BIT);
  if (g_k >= 8.0f) pattern |= HW_LED_MASK(HW_LED_F_BIT);
  return pattern;
}

// conductance leds + soma flash + axon sequence
void leds_experiment_update(uint16_t activity, bool spike, bool voltage_clamp, uint32_t now_ms) {
  static const uint8_t axon_bits[5] = {
    HW_LED_AXON_1_BIT, HW_LED_AXON_2_BIT, HW_LED_AXON_3_BIT,
    HW_LED_AXON_4_BIT, HW_LED_AXON_5_BIT
  };
  const uint16_t activity_mask = HW_LED_MASK(HW_LED_A_BIT) | HW_LED_MASK(HW_LED_B_BIT)
                               | HW_LED_MASK(HW_LED_C_BIT) | HW_LED_MASK(HW_LED_D_BIT)
                               | HW_LED_MASK(HW_LED_E_BIT) | HW_LED_MASK(HW_LED_F_BIT);
  uint16_t pattern = activity & activity_mask;
  // no firing animation when voltage is imposed
  if (voltage_clamp) {
    spike_active = false;
  } else if (spike) {
    spike_active = true;
    spike_started = now_ms;
  }
  if (spike_active) {
    uint32_t elapsed = now_ms - spike_started;
    // soma flash (100 real ms)
    if (elapsed < 100U) pattern |= HW_LED_MASK(HW_SOMA_LED_BIT);
    // one axon led every 60 real ms (illustrative)
    uint32_t index = elapsed / 60U;
    if (index < 5U) pattern |= HW_LED_MASK(axon_bits[index]);
    else spike_active = false;
  }
  // write only when the output changes
  if (pattern != current_pattern) leds_write(pattern);
}

// check the 300 ms animation window (real time)
bool leds_animation_active(uint32_t now_ms) {
  return spike_active && (uint32_t)(now_ms - spike_started) < 300U;
}
