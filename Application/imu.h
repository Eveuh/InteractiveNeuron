/**
 * @file imu.h
 * @brief Verify SPI IMU communication.
 * @author Philipp Schilk 2023
 */
#ifndef IMU_H
#define IMU_H

#include "FreeRTOS.h"
#include "power.h"
#include "task.h"
#include <stdbool.h>
#include <stdint.h>

struct imu_sample {
  int16_t acc_x;
  int16_t acc_y;
  int16_t acc_z;
};

typedef enum {
  IMU_READ_ERROR = -1,
  IMU_READ_EMPTY = 0,
  IMU_READ_READY = 1
} ImuReadResult;

bool imu_check_connection(void);
bool imu_init(void);
bool imu_read_sample(struct imu_sample *sample);
ImuReadResult imu_poll_sample(struct imu_sample *sample);
bool imu_flush(void);

#define IMU_DEBUG          1
#define IMU_SAMPLE_RATE_HZ 30U
#define IMU_SAMPLE_COUNT   60U
#define IMU_PAUSE_MS       2000U
#define IMU_IDLE_MS        15000U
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
  PowerEstimate power_a;
  PowerEstimate power_b;
} ImuReport;

int imu_task_setup(TaskHandle_t application);
bool imu_task_get_report(ImuReport *report);
void imu_task_experiment(bool active);

#endif /* IMU_H */
