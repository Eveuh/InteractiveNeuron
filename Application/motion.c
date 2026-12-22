/**
 * @file motion.c
 * @brief shared accelerometer changes + two motion features
 */

#include "motion.h"
#include <stddef.h>
#include <stdlib.h>

// consecutive xyz changes (sum of absolute differences)
uint32_t motion_changes(const struct imu_sample *samples, uint32_t count, uint32_t *changes) {
  if (samples == NULL || changes == NULL || count < 2U) return 0U;
  for (uint32_t i = 1U; i < count; i++) {
    // subtract in 32 bits (the difference may exceed int16 range)
    int32_t dx = (int32_t)samples[i].acc_x - samples[i - 1U].acc_x;
    int32_t dy = (int32_t)samples[i].acc_y - samples[i - 1U].acc_y;
    int32_t dz = (int32_t)samples[i].acc_z - samples[i - 1U].acc_z;
    changes[i - 1U] = (uint32_t)(labs(dx) + labs(dy) + labs(dz));
  }
  return count - 1U;
}

// -------- ALGORITHM A ---------
// detector a feature (largest raw-count change)
uint32_t motion_peak(const uint32_t *changes, uint32_t count) {
  if (changes == NULL || count == 0U) return 0U;
  uint32_t peak = 0U;
  for (uint32_t i = 0U; i < count; i++) {
    if (changes[i] > peak) peak = changes[i];
  }
  return peak;
}

// detector b feature (integer mean raw-count change)
uint32_t motion_mean(const uint32_t *changes, uint32_t count) {
  if (changes == NULL || count == 0U) return 0U;
  // wide sum + integer division (fraction discarded)
  uint64_t sum = 0U;
  for (uint32_t i = 0U; i < count; i++) {
    sum += changes[i];
  }
  return (uint32_t)(sum / count);
}
