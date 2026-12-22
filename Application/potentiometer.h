/**
 * @file potentiometer.h
 * @brief adc reading + current/voltage command scaling
 */

#ifndef POTENTIOMETER_H
#define POTENTIOMETER_H

#include <stdbool.h>
#include <stdint.h>

// read the 12-bit adc + clamp endpoints (false on error)
bool potentiometer_read(uint32_t *raw);
// scale 0-4095 to a 0-20 current command (microamps per cm2)
float potentiometer_current(uint32_t raw);
// scale 0-4095 to -80 through +40 millivolts
float potentiometer_voltage(uint32_t raw);

#endif
