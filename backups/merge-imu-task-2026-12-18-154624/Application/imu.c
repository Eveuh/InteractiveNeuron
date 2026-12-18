/**
 * @file imu.c
 * @brief SPI IMU communication.
 * @author Eve Marceau 2026
 */

#include "imu.h"
#include "main.h"
#include <stdio.h>

#include "lsm6dsv16bx.h"

static lsm6dsv16bx_err_t read_regs(uint8_t reg_adr, uint32_t n, uint8_t *buf);
static lsm6dsv16bx_err_t write_regs(uint8_t reg_adr, uint32_t n, const uint8_t *buf);

bool imu_check_connection(void) {

  uint8_t buf = 0;
  printf("Reading IMU Sensor WHOAMI Register...\r\n");
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);
  HAL_Delay(10);

  if (read_regs(0x0FU, 1U, &buf) != E_LSM6DSV16BX_SUCCESS) {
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

static lsm6dsv16bx_err_t read_regs(uint8_t reg_adr, uint32_t n, uint8_t *buf) {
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

static lsm6dsv16bx_err_t write_regs(uint8_t reg_adr, uint32_t n, const uint8_t *buf) {
  if (buf == NULL) return E_LSM6DSV16BX_NULLPTR_ERR;
  if (n == 0U || reg_adr >= 0x80U || n > 0x80U - reg_adr) return E_LSM6DSV16BX_COM_ERR;

  for (uint8_t i = 0; i < n; i++) {
    uint8_t tx[2] = {(reg_adr + i), buf[i]};
    HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_RESET);
    HAL_StatusTypeDef status = HAL_SPI_Transmit(&hspi2, tx, 2U, 100U);
    HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);
    if (status != HAL_OK) {
      return E_LSM6DSV16BX_COM_ERR;
    }
  }
  return E_LSM6DSV16BX_SUCCESS;
}

// the driver’s handle
static struct lsm6dsv16bx_h h = {
    .write_regs = &write_regs,
    .read_regs = &read_regs,
};

// applies the global settings, starts acceleration acquisition at 30 Hz and ±4 g, and returns false if either
// configuration call fails
bool imu_init(void) {
  struct lsm6dsv16bx_global_conf conf_global = {
      .disable_i2c_i3c = false,                             // Disbale I2C/I3C interface.
      .spi_mode = LSM6DSV16BX_SIM_4WIRE,                    // SPI serial interface mode selection.
      .sdo_pu_en = false,                                   // Disable internal pull-up on SDO pin.
      .sda_pu_en = false,                                   // Disable internal pull-up on SDO pin.
      .tdm_wclk_pu_disable = true,                          // Disable internal pull-up on TDM WCLK pin.
      .tdm_out_pu_enable = false,                           // Disable internal pull-up on TDM OUT pin.
      .fifo_mode = LSM6DSV16BX_FIFO_MODE_CONTINOUS,         // FIFO in continous mode.
      .fifo_wtm = 20,                                       // Set FIFO watermark threshold for 20 sensor readings.
      .fifo_stop_on_wtm = false,                            // Do not stop sensing chain if fifo at threshold.
      .fifo_enable_odr_change = false,                      // Disable "ODR Changed" virtual sensor.
      .ts_en = false,                                       // Disable timestamp counter.
      .fifo_ts_batch_rate = LSM6DSV16BX_DEC_TS_BATCH_FALSE, // Timestamp fifo batching, not used.
  };

  // Init device, apply global config:
  if (lsm6dsv16bx_init(&h, &conf_global) != E_LSM6DSV16BX_SUCCESS) {
    return false;
  }

  // Configure and start accelerometer:
  struct lsm6dsv16bx_xl_conf conf_xl = {
      .mode = LSM6DSV16BX_OP_MODE_XL_HIGH_PERF, // High-performance mode.
      .odr = LSM6DSV16BX_ODR_XL_30HZ,           // 30Hz sample rate.
      .fs_xl = LSM6DSV16BX_FS_XL_4G,            // +/- 4G scale.
      .hp_slope_xl_en = false,
      .lpf2_xl_en = false,
      .hp_lpf2_xl_bw = 0,
      .offset_enable = false,
      .offset_weight = LSM6DSV16BX_USR_OFF_W_2_NEG10,
      .offset_x = 0,
      .offset_y = 0,
      .offset_z = 0,
      .batch_rate = LSM6DSV16BX_BDR_GY_XL_30HZ,
  };
  // makes the driver use your read/write functions to check the sensor, reset it and apply the global settings
  if (lsm6dsv16bx_config_xl(&h, &conf_xl) != E_LSM6DSV16BX_SUCCESS) {
    return false;
  }
  return true;
}

ImuReadResult imu_poll_sample(struct imu_sample *sample) {
  if (sample == NULL) return IMU_READ_ERROR;
  struct lsm6dsv16bx_fifo_status fifo_status;
  if (lsm6dsv16bx_fifo_get_status(&h, &fifo_status) != E_LSM6DSV16BX_SUCCESS) return IMU_READ_ERROR;
  if (fifo_status.fifo_overflowing || fifo_status.fifo_overflow_latched) return IMU_READ_ERROR;
  if (fifo_status.fifo_fill == 0U) return IMU_READ_EMPTY;
  struct lsm6dsv16bx_sample buf;
  if (lsm6dsv16bx_fifo_read(&h, &buf) != E_LSM6DSV16BX_SUCCESS) return IMU_READ_ERROR;
  if (buf.tag != LSM6DSV16BX_TAG_SENSOR_XL_NC) return IMU_READ_ERROR;
  sample->acc_x = buf.x;
  sample->acc_y = buf.y;
  sample->acc_z = buf.z;
  return IMU_READ_READY;
}

bool imu_read_sample(struct imu_sample *sample) { return imu_poll_sample(sample) == IMU_READ_READY; }

bool imu_flush(void) { return lsm6dsv16bx_fifo_flush(&h) == E_LSM6DSV16BX_SUCCESS; }
