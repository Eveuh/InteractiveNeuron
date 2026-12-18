#ifndef MOTION_H
#define MOTION_H

#include "imu.h"
#include <stdint.h>

uint32_t motion_changes(const struct imu_sample *samples, uint32_t count, uint32_t *changes);
uint32_t motion_peak(const uint32_t *changes, uint32_t count);
uint32_t motion_mean(const uint32_t *changes, uint32_t count);

#endif
