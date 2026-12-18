#ifndef POWER_H
#define POWER_H

#include <stdint.h>

typedef struct {
  float active_ms;
  float sleep_ms;
  float active_energy_uj;
  float sleep_energy_uj;
  float total_energy_uj;
} PowerEstimate;

PowerEstimate power_estimate(uint32_t acquisition_ms, uint32_t processing_cycles,
                             uint32_t sleep_ms, uint32_t clock_hz);

#endif
