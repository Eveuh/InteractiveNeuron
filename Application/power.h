/**
 * @file power.h
 * @brief cpu sleep hook + active/sleep energy estimates
 */

#ifndef POWER_H
#define POWER_H

#include <stdint.h>

// durations in ms + energies in microjoules (nominal sleep)
typedef struct {
  float active_ms;
  float sleep_ms;
  float active_energy_uj;
  float sleep_energy_uj;
  float total_energy_uj;
} PowerEstimate;

// energy model for acquisition + one algorithm + nominal sleep
PowerEstimate power_estimate(uint32_t acquisition_ms, uint32_t processing_cycles,
                             uint32_t sleep_ms, uint32_t clock_hz);

#endif
