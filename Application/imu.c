/**
 * @file imu.c
 * @brief imu config + acquisition + motion comparison
 * @author Eve Marceau 2026
 */

#include "imu.h"
#include "main.h"
#include "motion.h"
#include "queue.h"
#include <stdio.h>

#include "lsm6dsv16bx.h"

static lsm6dsv16bx_err_t read_regs(uint8_t reg_adr, uint32_t n, uint8_t *buf);
static lsm6dsv16bx_err_t write_regs(uint8_t reg_adr, uint32_t n, const uint8_t *buf);

// manual whoami check (expected 0x71)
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

// read consecutive registers through polling spi
static lsm6dsv16bx_err_t read_regs(uint8_t reg_adr, uint32_t n, uint8_t *buf) {
  if (buf == NULL) return E_LSM6DSV16BX_NULLPTR_ERR;
  if (n == 0U || n > UINT16_MAX) return E_LSM6DSV16BX_COM_ERR;

  // bit 7 selects a register read
  uint8_t command = reg_adr | 0x80U;
  // chip select low for both address + data
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_RESET);
  HAL_StatusTypeDef status = HAL_SPI_Transmit(&hspi2, &command, 1U, 100U);
  if (status == HAL_OK) {
    status = HAL_SPI_Receive(&hspi2, buf, (uint16_t)n, 100U);
  }
  // release the chip even if a transfer failed
  HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET);

  return status == HAL_OK ? E_LSM6DSV16BX_SUCCESS : E_LSM6DSV16BX_COM_ERR;
}

// write consecutive registers (address/value pairs)
static lsm6dsv16bx_err_t write_regs(uint8_t reg_adr, uint32_t n, const uint8_t *buf) {
  if (buf == NULL) return E_LSM6DSV16BX_NULLPTR_ERR;
  if (n == 0U || reg_adr >= 0x80U || n > 0x80U - reg_adr) return E_LSM6DSV16BX_COM_ERR;

  // one chip-select cycle per register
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
// driver callbacks (spi read/write)
static struct lsm6dsv16bx_h h = {
    .write_regs = &write_regs,
    .read_regs = &read_regs,
};

// applies the global settings, starts acceleration acquisition at 30 Hz and ±4 g, and returns false if either
// configuration call fails
// imu init + accelerometer config (30 hz, +/-4 g)
bool imu_init(void) {
  struct lsm6dsv16bx_global_conf conf_global = {
      .disable_i2c_i3c = false,                             // leave this disable option off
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
  // apply accelerometer settings (driver init already checked + reset the device)
  if (lsm6dsv16bx_config_xl(&h, &conf_xl) != E_LSM6DSV16BX_SUCCESS) {
    return false;
  }
  return true;
}

// read one fifo frame (ready, empty or error)
ImuReadResult imu_poll_sample(struct imu_sample *sample) {
  if (sample == NULL) return IMU_READ_ERROR;
  struct lsm6dsv16bx_fifo_status fifo_status;
  if (lsm6dsv16bx_fifo_get_status(&h, &fifo_status) != E_LSM6DSV16BX_SUCCESS) return IMU_READ_ERROR;
  // reject overflow (sample sequence no longer reliable)
  if (fifo_status.fifo_overflowing || fifo_status.fifo_overflow_latched) return IMU_READ_ERROR;
  if (fifo_status.fifo_fill == 0U) return IMU_READ_EMPTY;
  struct lsm6dsv16bx_sample buf;
  if (lsm6dsv16bx_fifo_read(&h, &buf) != E_LSM6DSV16BX_SUCCESS) return IMU_READ_ERROR;
  // accept accelerometer frames only
  if (buf.tag != LSM6DSV16BX_TAG_SENSOR_XL_NC) return IMU_READ_ERROR;
  sample->acc_x = buf.x;
  sample->acc_y = buf.y;
  sample->acc_z = buf.z;
  return IMU_READ_READY;
}

// true only for a valid sample (empty/error both false)
bool imu_read_sample(struct imu_sample *sample) { return imu_poll_sample(sample) == IMU_READ_READY; }
// discard old fifo data before a recording
bool imu_flush(void) { return lsm6dsv16bx_fifo_flush(&h) == E_LSM6DSV16BX_SUCCESS; }

#define IMU_STACK_SIZE 384U

// task + buffers use static storage
static StaticTask_t imu_tcb;
static StackType_t imu_stack[IMU_STACK_SIZE];
// one report slot shared with the application task
static StaticQueue_t report_queue_control;
static uint8_t report_queue_storage[sizeof(ImuReport)];
static QueueHandle_t report_queue;
static TaskHandle_t application_task;
static struct imu_sample imu_trace[IMU_SAMPLE_COUNT];
static uint32_t changes[IMU_SAMPLE_COUNT - 1U];
static volatile uint32_t experiments_started;
static volatile bool experiment_running;

// collect 60 samples + measure acquisition time
static bool imu_record_window(ImuReport *report) {
  // start with fresh fifo data
  if (!imu_flush()) return false;

  TickType_t started = xTaskGetTickCount();
  // wait up to 2.2 s for the full window
  while (report->count < IMU_SAMPLE_COUNT && (TickType_t)(xTaskGetTickCount() - started) < pdMS_TO_TICKS(2200)) {
    ImuReadResult result = imu_poll_sample(&imu_trace[report->count]);
    if (result == IMU_READ_READY) {
      report->count++;
    } else if (result == IMU_READ_ERROR) {
      break;
    } else {
      // fifo empty (sensor still samples at 30 hz)
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
  report->acquisition_ms = (xTaskGetTickCount() - started) * portTICK_PERIOD_MS;
  return report->count == IMU_SAMPLE_COUNT;
}

// shared changes + separate cycle measurements for a/b
static void imu_process_window(ImuReport *report) {
  // both detectors use the same 59 changes
  motion_changes(imu_trace, IMU_SAMPLE_COUNT, changes);
  // time a only (no acquisition, preprocessing or uart)
  taskENTER_CRITICAL();
  uint32_t start = DWT->CYCCNT;
  report->peak = motion_peak(changes, IMU_SAMPLE_COUNT - 1U);
  uint32_t stop = DWT->CYCCNT;
  taskEXIT_CRITICAL();
  report->peak_cycles = stop - start;
  // time b only (same data + same clock)
  taskENTER_CRITICAL();
  start = DWT->CYCCNT;
  report->mean = motion_mean(changes, IMU_SAMPLE_COUNT - 1U);
  stop = DWT->CYCCNT;
  taskEXIT_CRITICAL();
  report->mean_cycles = stop - start;
  report->profiling_available = report->peak_cycles > 0U && report->mean_cycles > 0U;
}

// record + process + notify + pause + publish report
static void imu_task_entry(void *args) {
  (void)args;
  // publish init failure + suspend this task
  if (!imu_init()) {
    ImuReport error_report = {0};
    xQueueOverwrite(report_queue, &error_report);
    xTaskNotifyGive(application_task);
    for (;;)
      vTaskSuspend(NULL);
  }

  // enable the cycle counter
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  // startup settling delay before the first window
  vTaskDelay(pdMS_TO_TICKS(100));
  uint32_t window_number = 0U;

  while (1) {
    ImuReport report = {0};
    report.initialized = true;
    report.core_hz = SystemCoreClock;
    report.sequence = ++window_number;
    // save experiment activity at the start of this cycle
    uint32_t experiments_before = experiments_started;
    bool experiment_was_running = experiment_running;

    // acquire first, then process the complete window
    report.valid = imu_record_window(&report);
    if (report.valid) {
      imu_process_window(&report);
      bool peak_detected = report.peak >= IMU_PEAK_THRESHOLD;
      bool mean_detected = report.mean >= IMU_MEAN_THRESHOLD;
      // either detector can notify activity
      if (peak_detected || mean_detected) xTaskNotifyGive(application_task);
    } else {
      xTaskNotifyGive(application_task);
    }

    // pause every time (not measured cpu sleep)
    vTaskDelay(pdMS_TO_TICKS(IMU_PAUSE_MS));
    // separate estimates for a/b (one algorithm per modelled cycle)
    report.power_a = power_estimate(report.acquisition_ms, report.peak_cycles, IMU_PAUSE_MS, report.core_hz);
    report.power_b = power_estimate(report.acquisition_ms, report.mean_cycles, IMU_PAUSE_MS, report.core_hz);
    // flag any overlap with a neuron experiment
    report.experiment_active =
        experiment_was_running || experiment_running || experiments_started != experiments_before;
    // keep the newest report (application prints it later)
    xQueueOverwrite(report_queue, &report);
  }
}

// create the report queue + static imu task (0 = success)
int imu_task_setup(TaskHandle_t application) {
  if (application == NULL) return 1;
  application_task = application;
  // queue length one (no growing report backlog)
  report_queue = xQueueCreateStatic(1U, sizeof(ImuReport), report_queue_storage, &report_queue_control);
  if (report_queue == NULL) return 1;

  // separate task for acquisition + processing
  TaskHandle_t imu_task = xTaskCreateStatic(imu_task_entry, "imu", IMU_STACK_SIZE, NULL, 3U, imu_stack, &imu_tcb);
  if (imu_task == NULL) return 1;
  return 0;
}

// read the latest queued report (no waiting)
bool imu_task_get_report(ImuReport *report) {
  if (report == NULL) return false;
  return xQueueReceive(report_queue, report, 0U) == pdPASS;
}

// track neuron activity for overlapping energy estimates
void imu_task_experiment(bool active) {
  taskENTER_CRITICAL();
  if (active) experiments_started++;
  experiment_running = active;
  taskEXIT_CRITICAL();
}
