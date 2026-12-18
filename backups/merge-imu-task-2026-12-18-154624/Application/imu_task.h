#ifndef IMU_TASK_H
#define IMU_TASK_H

#include "FreeRTOS.h"
#include "task.h"
#include "power.h"
#include <stdbool.h>
#include <stdint.h>

#define IMU_SAMPLE_RATE_HZ 30U
#define IMU_SAMPLE_COUNT 60U
#define IMU_PAUSE_MS 2000U
#define IMU_IDLE_MS 15000U
#define IMU_PEAK_THRESHOLD 1200U
#define IMU_MEAN_THRESHOLD 120U

typedef struct {
  uint32_t sequence;
  uint32_t count;
  uint32_t acquisition_ms;
  uint32_t core_hz;
  uint32_t peak;
  uint32_t mean;
  uint32_t peak_cycles;
  uint32_t mean_cycles;
  bool valid;
  bool initialized;
  bool profiling_available;
  bool experiment_active;
  PowerMeasurement power;
} ImuReport;

int imu_task_setup(TaskHandle_t application);
bool imu_task_get_report(ImuReport *report);
void imu_task_experiment(bool active);

#endif
