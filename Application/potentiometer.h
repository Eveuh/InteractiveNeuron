#ifndef POTENTIOMETER_H
#define POTENTIOMETER_H

#include <stdbool.h>
#include <stdint.h>

bool potentiometer_read(uint32_t *raw);
float potentiometer_current(uint32_t raw);
float potentiometer_voltage(uint32_t raw);

#endif
