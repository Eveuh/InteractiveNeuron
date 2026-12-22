/**
 * @file imu.h
 * @brief imu config + acquisition + motion comparison
 * @author Philipp Schilk 2023
 */
#ifndef IMU_H
#define IMU_H

#include "FreeRTOS.h"
#include "power.h"
#include "task.h"
#include <stdbool.h>
#include <stdint.h>

// raw xyz counts (not converted to g)
struct imu_sample {
  int16_t acc_x;
  int16_t acc_y;
  int16_t acc_z;
};

// distinguish empty fifo from a read error
typedef enum {
  IMU_READ_ERROR = -1,
  IMU_READ_EMPTY = 0,
  IMU_READ_READY = 1
} ImuReadResult;

// manual whoami check (expected 0x71)
bool imu_check_connection(void);
// imu init + accelerometer config (30 hz, +/-4 g)
bool imu_init(void);
// true only for a valid sample (empty/error both false)
bool imu_read_sample(struct imu_sample *sample);
// read one fifo frame (ready, empty or error)
ImuReadResult imu_poll_sample(struct imu_sample *sample);
// discard old fifo data before a recording
bool imu_flush(void);

// output detail only (algorithms still run at either setting)
#define IMU_DEBUG          1 // 1 for IMU comparaison
#define IMU_SAMPLE_RATE_HZ 30U
#define IMU_SAMPLE_COUNT   60U
#define IMU_PAUSE_MS       2000U
#define IMU_IDLE_MS        15000U
// initial feature thresholds (raw-count changes)
#define IMU_PEAK_THRESHOLD 1200U
#define IMU_MEAN_THRESHOLD 120U

// one window incl. a/b timing + energy estimates
typedef struct {
  uint32_t sequence; // window number
  uint32_t count; // sample count
  uint32_t acquisition_ms; // duration (ms)
  uint32_t core_hz; // cpu frequency
  uint32_t peak;
  uint32_t mean;
  uint32_t peak_cycles;
  uint32_t mean_cycles;
  bool valid; // complete window
  bool initialized; // imu configured
  bool profiling_available; // timing available
  bool experiment_active;
  PowerEstimate power_a;
  PowerEstimate power_b;
} ImuReport;

// create the report queue + static imu task (0 = success)
int imu_task_setup(TaskHandle_t application);
// read the latest queued report (no waiting)
bool imu_task_get_report(ImuReport *report);
// track neuron activity for overlapping energy estimates
void imu_task_experiment(bool active);

#endif /* IMU_H */
