#ifndef POWER_H
#define POWER_H

#include <stdint.h>

typedef struct {
  uint32_t timer;
  uint64_t sleep_ticks;
} PowerSnapshot;

typedef struct {
  uint32_t active_us;
  uint32_t sleep_us;
  uint32_t active_energy_nj;
  uint32_t sleep_energy_nj;
} PowerMeasurement;

PowerSnapshot power_snapshot(void);
PowerMeasurement power_measure(PowerSnapshot start, PowerSnapshot end, uint32_t core_hz);
uint32_t power_timer_hz(void);

#endif
