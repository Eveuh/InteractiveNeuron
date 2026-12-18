#include "imu_task.h"
#include "imu.h"
#include "main.h"
#include "motion.h"
#include "queue.h"

#define IMU_STACK_SIZE 384U

static StaticTask_t imu_tcb;
static StackType_t imu_stack[IMU_STACK_SIZE];
static StaticQueue_t report_queue_control;
static uint8_t report_queue_storage[sizeof(ImuReport)];
static QueueHandle_t report_queue;
static TaskHandle_t application_task;
static struct imu_sample imu_trace[IMU_SAMPLE_COUNT];
static uint32_t changes[IMU_SAMPLE_COUNT - 1U];
static volatile uint32_t experiment_epoch;
static volatile bool experiment_running;

static uint32_t profile(uint32_t (*algorithm)(const uint32_t *, uint32_t), uint32_t *value) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  __DSB();
  __ISB();
  uint32_t start = DWT->CYCCNT;
  *value = algorithm(changes, IMU_SAMPLE_COUNT - 1U);
  __asm volatile("" ::: "memory");
  uint32_t cycles = DWT->CYCCNT - start;
  __set_PRIMASK(primask);
  return cycles;
}

static void imu_task_entry(void *args) {
  (void)args;
  ImuReport report = {0};
  report.core_hz = SystemCoreClock;
  report.initialized = imu_init();
  if (!report.initialized) {
    xQueueOverwrite(report_queue, &report);
    xTaskNotifyGive(application_task);
    for (;;) vTaskSuspend(NULL);
  }
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  uint32_t counter = DWT->CYCCNT;
  for (volatile uint32_t i = 0U; i < 32U; i++) __NOP();
  report.profiling_available = DWT->CYCCNT != counter;
  vTaskDelay(pdMS_TO_TICKS(100));

  for (;;) {
    PowerSnapshot cycle_start = power_snapshot();
    uint32_t epoch = experiment_epoch;
    report.experiment_active = experiment_running;
    report.sequence++;
    report.count = 0U;
    report.valid = imu_flush();
    TickType_t started = xTaskGetTickCount();
    while (report.valid && report.count < IMU_SAMPLE_COUNT &&
           (TickType_t)(xTaskGetTickCount() - started) < pdMS_TO_TICKS(2200)) {
      ImuReadResult result = imu_poll_sample(&imu_trace[report.count]);
      if (result == IMU_READ_READY) report.count++;
      else if (result == IMU_READ_ERROR) report.valid = false;
      else vTaskDelay(pdMS_TO_TICKS(5));
    }
    report.acquisition_ms = (uint32_t)((xTaskGetTickCount() - started) * portTICK_PERIOD_MS);
    report.valid = report.valid && report.count == IMU_SAMPLE_COUNT;
    report.peak = report.mean = report.peak_cycles = report.mean_cycles = 0U;
    if (report.valid) {
      motion_changes(imu_trace, IMU_SAMPLE_COUNT, changes);
      if (report.profiling_available) {
        report.peak_cycles = profile(motion_peak, &report.peak);
        report.mean_cycles = profile(motion_mean, &report.mean);
      } else {
        report.peak = motion_peak(changes, IMU_SAMPLE_COUNT - 1U);
        report.mean = motion_mean(changes, IMU_SAMPLE_COUNT - 1U);
      }
      if (report.peak >= IMU_PEAK_THRESHOLD || report.mean >= IMU_MEAN_THRESHOLD)
        xTaskNotifyGive(application_task);
    } else xTaskNotifyGive(application_task);
    vTaskDelay(pdMS_TO_TICKS(IMU_PAUSE_MS));
    report.power = power_measure(cycle_start, power_snapshot(), report.core_hz);
    report.experiment_active |= experiment_running || epoch != experiment_epoch;
    xQueueOverwrite(report_queue, &report);
  }
}

int imu_task_setup(TaskHandle_t application) {
  application_task = application;
  report_queue = xQueueCreateStatic(1U, sizeof(ImuReport), report_queue_storage, &report_queue_control);
  if (report_queue == NULL || application == NULL) return 1;
  return xTaskCreateStatic(imu_task_entry, "imu", IMU_STACK_SIZE, NULL, 3U, imu_stack, &imu_tcb) == NULL;
}

bool imu_task_get_report(ImuReport *report) {
  return report != NULL && xQueueReceive(report_queue, report, 0U) == pdPASS;
}

void imu_task_experiment(bool active) {
  taskENTER_CRITICAL();
  if (active) experiment_epoch++;
  experiment_running = active;
  taskEXIT_CRITICAL();
}
