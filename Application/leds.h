/**
 * @file leds.h
 * @brief shift-register outputs + neuron led animation
 */

#ifndef LEDS_H
#define LEDS_H

#include <stdbool.h>
#include <stdint.h>

// configure data/clock/latch + switch leds off
void leds_init(void);
// shift 16 bits + latch the outputs (unused bits off)
void leds_write(uint16_t pattern);
// change only the soma bit (keep other leds)
void leds_soma(bool on);
// last written output mask
uint16_t leds_current_pattern(void);
// conductance levels to led mask (sodium a-c, potassium d-f)
uint16_t leds_channel_pattern(float g_na, float g_k);
// cancel the animation + switch leds off
void leds_experiment_reset(void);
// conductance leds + soma flash + axon sequence
void leds_experiment_update(uint16_t activity, bool spike, bool voltage_clamp, uint32_t now_ms);
// check the 300 ms animation window (real time)
bool leds_animation_active(uint32_t now_ms);

#endif
