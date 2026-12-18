#include "potentiometer.h"
#include "main.h"

bool potentiometer_read(uint32_t *raw) {
  if (HAL_ADC_PollForConversion(&hadc1, 10U) != HAL_OK) {
    return false;
  }
  *raw = HAL_ADC_GetValue(&hadc1);
  if (*raw > 4095U) return false;
  if (*raw <= 16U) *raw = 0U;
  else if (*raw >= 4079U) *raw = 4095U;
  return true;
}

float potentiometer_current(uint32_t raw) {
  if (raw > 4095U) raw = 4095U;
  return 20.0f * (float)raw / 4095.0f;
}

float potentiometer_voltage(uint32_t raw) {
  if (raw > 4095U) raw = 4095U;
  return -80.0f + 120.0f * (float)raw / 4095.0f;
}
