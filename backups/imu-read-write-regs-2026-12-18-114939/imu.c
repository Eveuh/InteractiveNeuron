/**
 * @file imu.c
 * @brief SPI IMU communication.
 * @author Eve Marceau 2026
 */

#include "imu.h"
#include "main.h"
#include <stdio.h>

#include "lsm6dsv16bx.h"

static lsm6dsv16bx_err_t read_registers(uint8_t reg_adr, uint32_t n, uint8_t *buf);

bool imu_check_connection(void) {

  uint8_t buf = 0;
  printf("Reading IMU Sensor WHOAMI Register...\r\n");
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);
  HAL_Delay(10);

  if (read_registers(0x0FU, 1U, &buf) != E_LSM6DSV16BX_SUCCESS) {
    printf("IMU SPI read failed.\r\n");
    return false;
  }

  printf("Expected WHOAMI value: 0x71, Actual WHOAMI value: 0x%02X\r\n", buf);

  if (buf != 0x71) {
    printf("WHOAMI Value Wrong!\r\n");
    return false;
  }

  return true;
}

static lsm6dsv16bx_err_t read_registers(uint8_t reg_adr, uint32_t n, uint8_t *buf) {
  if (buf == NULL) return E_LSM6DSV16BX_NULLPTR_ERR;
  if (n == 0U || n > UINT16_MAX) return E_LSM6DSV16BX_COM_ERR;

  uint8_t command = reg_adr | 0x80U;
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_RESET);
  HAL_StatusTypeDef status = HAL_SPI_Transmit(&hspi2, &command, 1U, 100U);
  if (status == HAL_OK) {
    status = HAL_SPI_Receive(&hspi2, buf, (uint16_t)n, 100U);
  }
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);

  return status == HAL_OK ? E_LSM6DSV16BX_SUCCESS : E_LSM6DSV16BX_COM_ERR;
}

static lsm6dsv16bx_err_t read_regs(uint8_t reg_adr, uint32_t n, uint8_t *buf) {
  reg_adr |= 0x80;
  if (rtos_spi2_transmit_receive(IMU_CS_GPIO_Port, IMU_CS_Pin, &reg_adr, 1, buf, n, 10) != 0) {
    return E_LSM6DSV16BX_COM_ERR;
  }
  return E_LSM6DSV16BX_SUCCESS;
}

static lsm6dsv16bx_err_t write_regs(uint8_t reg_adr, uint32_t n, const uint8_t *buf) {
  for (uint8_t i = 0; i < n; i++) {
    uint8_t tx[2] = {(reg_adr + i), buf[i]};
    if (rtos_spi2_transmit(IMU_CS_GPIO_Port, IMU_CS_Pin, tx, 2, 10) != 0) {
      return E_LSM6DSV16BX_COM_ERR;
    }
  }
  return E_LSM6DSV16BX_SUCCESS;
}