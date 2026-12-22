/**
 * @file hardware_map.h
 * @brief prototype pins + touch roles + led output bits
 * Physical wiring
 * Chip A receives STM32 DATA; chip B receives A's serial output.
 */

#ifndef HARDWARE_MAP_H
#define HARDWARE_MAP_H

#include "main.h"
#include <stdint.h>

// All six prototype signal GPIOs belong to GPIOA.
#define HW_DATA_PIN     GPIO_PIN_7  // PA7, CN10 pin 15 -> chip A DS pin 14.
#define HW_CLOCK_PIN    GPIO_PIN_5  // PA5, CN10 pin 11 -> both SHCP pins 11.
#define HW_LATCH_PIN    GPIO_PIN_10 // PA10, CN10 pin 33 -> both STCP pins 12.
#define HW_TOUCH_T1_PIN GPIO_PIN_0  // PA0, CN7 pin 28.
#define HW_TOUCH_T2_PIN GPIO_PIN_1  // PA1, CN7 pin 30.
#define HW_TOUCH_T3_PIN GPIO_PIN_8  // PA8, CN10 pin 23.

// Confirmed logical roles; raw channels are zero-based T1/T2/T3.
#define HW_TOUCH_E1_CHANNEL 0U
#define HW_TOUCH_E2_CHANNEL 2U
#define HW_TOUCH_I_CHANNEL  1U
#define HW_TOUCH_E1_PIN     HW_TOUCH_T1_PIN // E1 -> PA0.
#define HW_TOUCH_E2_PIN     HW_TOUCH_T3_PIN // E2 -> PA8.
#define HW_TOUCH_I_PIN      HW_TOUCH_T2_PIN // I  -> PA1.

// bit positions in the shifted word (not chip pin numbers)
enum {
  HW_LED_A_BIT = 1,       // Label a: A Q1, pin 1.
  HW_LED_B_BIT = 2,       // Label b: A Q2, pin 2.
  HW_LED_C_BIT = 3,       // Label c: A Q3, pin 3.
  HW_LED_D_BIT = 4,       // Label d: A Q4, pin 4.
  HW_LED_E_BIT = 5,       // Label e: A Q5, pin 5.
  HW_LED_F_BIT = 6,       // Label f: A Q6, pin 6 (previously extra x).
  HW_LED_AXON_1_BIT = 7,  // Axon 1: A Q7, pin 7.
  HW_LED_AXON_2_BIT = 9,  // Axon 2: B Q1, pin 1.
  HW_LED_AXON_3_BIT = 10, // Axon 3: B Q2, pin 2.
  HW_LED_AXON_4_BIT = 11, // Axon 4: B Q3, pin 3.
  HW_LED_AXON_5_BIT = 12, // Axon 5: B Q4, pin 4.
  HW_SOMA_LED_BIT = 13    // Soma: B Q5, pin 5; mask 0x2000.
};

// convert a bit position to its output mask
#define HW_LED_MASK(bit) ((uint16_t)(UINT32_C(1) << (bit)))

// Unused outputs: A Q0 (bit 0), B Q0 (bit 8), B Q6/Q7 (bits 14/15).
#define HW_UNUSED_LED_MASK UINT16_C(0xC101)

#endif
