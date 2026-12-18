/**
 * @file test_imu.h
 * @brief Verify SPI IMU communication.
 * @author Philipp Schilk 2023
 */
#ifndef IMU_H
#define IMU_H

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

#endif /* IMU_H */
