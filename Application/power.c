#include "power.h"
#include "main.h"

void vApplicationIdleHook(void) {
  HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI);
}

PowerEstimate power_estimate(uint32_t acquisition_ms, uint32_t processing_cycles,
                             uint32_t sleep_ms, uint32_t clock_hz) {
  PowerEstimate estimate = {0};
  if (clock_hz == 0U) return estimate;

  float clock_mhz = clock_hz / 1000000.0f;
  float processing_ms = processing_cycles * 1000.0f / clock_hz;
  float active_power_mw = 0.5f * clock_mhz;
  float sleep_power_mw = 0.015f;

  estimate.active_ms = acquisition_ms + processing_ms;
  estimate.sleep_ms = sleep_ms;
  estimate.active_energy_uj = active_power_mw * estimate.active_ms;
  estimate.sleep_energy_uj = sleep_power_mw * estimate.sleep_ms;
  estimate.total_energy_uj = estimate.active_energy_uj + estimate.sleep_energy_uj;
  return estimate;
}
