#include "motion.h"
#include <stddef.h>
#include <stdlib.h>

uint32_t motion_changes(const struct imu_sample *samples, uint32_t count, uint32_t *changes) {
  if (samples == NULL || changes == NULL || count < 2U) return 0U;
  for (uint32_t i = 1U; i < count; i++) {
    int32_t dx = (int32_t)samples[i].acc_x - samples[i - 1U].acc_x;
    int32_t dy = (int32_t)samples[i].acc_y - samples[i - 1U].acc_y;
    int32_t dz = (int32_t)samples[i].acc_z - samples[i - 1U].acc_z;
    changes[i - 1U] = (uint32_t)(labs(dx) + labs(dy) + labs(dz));
  }
  return count - 1U;
}

// -------- ALGORITHM A ---------
uint32_t motion_peak(const uint32_t *changes, uint32_t count) {
  if (changes == NULL || count == 0U) return 0U;
  uint32_t peak = 0U;
  for (uint32_t i = 0U; i < count; i++) {
    if (changes[i] > peak) peak = changes[i];
  }
  return peak;
}

uint32_t motion_mean(const uint32_t *changes, uint32_t count) {
  if (changes == NULL || count == 0U) return 0U;
  uint64_t sum = 0U;
  for (uint32_t i = 0U; i < count; i++) {
    sum += changes[i];
  }
  return (uint32_t)(sum / count);
}
