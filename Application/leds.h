#ifndef LEDS_H
#define LEDS_H

#include <stdbool.h>
#include <stdint.h>

void leds_init(void);
void leds_write(uint16_t pattern);
void leds_soma(bool on);
uint16_t leds_current_pattern(void);
uint16_t leds_channel_pattern(float g_na, float g_k);
void leds_experiment_reset(void);
void leds_experiment_update(uint16_t activity, bool spike, bool voltage_clamp, uint32_t now_ms);
bool leds_animation_active(uint32_t now_ms);

#endif
