#include "power.h"
#include "main.h"

static volatile uint64_t sleep_ticks;

uint32_t power_timer_hz(void) {
  RCC_ClkInitTypeDef clocks;
  uint32_t latency;
  HAL_RCC_GetClockConfig(&clocks, &latency);
  uint32_t timer_hz = HAL_RCC_GetPCLK1Freq();
  if (clocks.APB1CLKDivider != RCC_HCLK_DIV1) timer_hz *= 2U;
  return timer_hz / (htim2.Instance->PSC + 1U);
}

void vApplicationIdleHook(void) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  if ((SCB->ICSR & (SCB_ICSR_PENDSVSET_Msk | SCB_ICSR_PENDSTSET_Msk)) == 0U) {
    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
    __DSB();
    uint32_t started = htim2.Instance->CNT;
    __WFI();
    sleep_ticks += (uint32_t)(htim2.Instance->CNT - started);
  }
  __set_PRIMASK(primask);
}

PowerSnapshot power_snapshot(void) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  PowerSnapshot result = {htim2.Instance->CNT, sleep_ticks};
  __set_PRIMASK(primask);
  return result;
}

PowerMeasurement power_measure(PowerSnapshot start, PowerSnapshot end, uint32_t core_hz) {
  uint64_t total = (uint32_t)(end.timer - start.timer);
  uint64_t asleep = end.sleep_ticks - start.sleep_ticks;
  if (asleep > total) asleep = total;
  uint32_t timer_hz = power_timer_hz();
  PowerMeasurement result = {0};
  if (timer_hz == 0U) return result;
  result.active_us = (uint32_t)((total - asleep) * 1000000U / timer_hz);
  result.sleep_us = (uint32_t)(asleep * 1000000U / timer_hz);
  result.active_energy_nj = (uint32_t)((uint64_t)result.active_us * core_hz / 2000000U);
  result.sleep_energy_nj = (uint32_t)((uint64_t)result.sleep_us * 15U / 1000U);
  return result;
}
