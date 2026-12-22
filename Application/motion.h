/**
 * @file motion.h
 * @brief shared accelerometer changes + two motion features
 */

#ifndef MOTION_H
#define MOTION_H

#include "imu.h"
#include <stdint.h>

// consecutive xyz changes (sum of absolute differences)
uint32_t motion_changes(const struct imu_sample *samples, uint32_t count, uint32_t *changes);
// detector a feature (largest raw-count change)
uint32_t motion_peak(const uint32_t *changes, uint32_t count);
// detector b feature (integer mean raw-count change)
uint32_t motion_mean(const uint32_t *changes, uint32_t count);

#endif
