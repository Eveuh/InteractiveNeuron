/**
 * @file test_imu.h
 * @brief Verify SPI IMU communication.
 * @author Philipp Schilk 2023
 */
#ifndef IMU_H
#define IMU_H

#include <stdbool.h>

bool imu_check_connection(void);
static lsm6dsv16bx_err_t read_registers(uint8_t reg_adr, uint32_t n, uint8_t *buf);

#endif /* IMU_H */
