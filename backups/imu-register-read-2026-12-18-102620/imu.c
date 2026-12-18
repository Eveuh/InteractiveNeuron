/**
 * @file imu.c
 * @brief SPI IMU communication.
 * @author Eve Marceau 2026
 */

#include "imu.h"
#include "main.h"
#include <stdio.h>

#include "lsm6dsv16bx.h"

bool imu_check_connection(void) {

  uint8_t buf = 0;
  printf("Reading IMU Sensor WHOAMI Register...\r\n");
  // Read WHOAMI (0x0F) Reg:
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);
  HAL_Delay(10);
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_RESET);
  HAL_Delay(1);

  buf = 0x8F; // 0x80 | 0x0F == READ 0x0F
  if (HAL_SPI_Transmit(&hspi2, &buf, 1, 100) != HAL_OK) {
    HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET); // release CS
    return false;
  }
  HAL_SPI_Receive(&hspi2, &buf, 1, 100);
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);

  printf("Expected WHOAMI value: 0x71, Actual WHOAMI value: 0x%02X\r\n", buf);

  if (buf != 0x71) {
    printf("WHOAMI Value Wrong!\r\n");
    return false;
  }

  return true;
}

static lsm6dsv16bx_err_t read_registers(uint8_t reg_adr, uint32_t n, uint8_t *buf) {}