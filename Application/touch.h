#ifndef TOUCH_H
#define TOUCH_H

#include <stdint.h>

#define TOUCH_E1_MASK UINT8_C(0x01)
#define TOUCH_E2_MASK UINT8_C(0x02)
#define TOUCH_I_MASK  UINT8_C(0x04)

void touch_init(void);
uint8_t touch_read_levels(void);
uint8_t touch_new_presses(uint8_t current, uint8_t previous);

#endif
