/**
 * @file touch.h
 * @brief touch levels + new-press detection
 */

#ifndef TOUCH_H
#define TOUCH_H

#include <stdint.h>

// logical input bits (not gpio pin numbers)
#define TOUCH_E1_MASK UINT8_C(0x01)
#define TOUCH_E2_MASK UINT8_C(0x02)
#define TOUCH_I_MASK  UINT8_C(0x04)

// configure the three touch inputs (pull-down)
void touch_init(void);
// mask of touched inputs (1 = touched, 0 = released)
uint8_t touch_read_levels(void);
// new touches only (caller must update the previous levels)
uint8_t touch_new_presses(uint8_t current, uint8_t previous);

#endif
