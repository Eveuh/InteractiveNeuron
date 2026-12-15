#ifndef LEDS_H
#define LEDS_H

#include <stdbool.h>
#include <stdint.h>

void leds_init(void);
void leds_write(uint16_t pattern);
void leds_soma(bool on);

#endif
