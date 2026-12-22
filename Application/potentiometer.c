/**
 * @file potentiometer.c
 * @brief adc reading + current/voltage command scaling
 */

#include "potentiometer.h"
#include "main.h"

// read the 12-bit adc + clamp endpoints (false on error)
bool potentiometer_read(uint32_t *raw) {
  if (HAL_ADC_PollForConversion(&hadc1, 10U) != HAL_OK) {
    return false;
  }
  *raw = HAL_ADC_GetValue(&hadc1);
  if (*raw > 4095U) return false;
  // endpoint deadband (avoid display flicker near min/max)
  if (*raw <= 16U) *raw = 0U;
  else if (*raw >= 4079U) *raw = 4095U;
  return true;
}

// scale 0-4095 to a 0-20 current command (microamps per cm2)
float potentiometer_current(uint32_t raw) {
  if (raw > 4095U) raw = 4095U;
  return 20.0f * (float)raw / 4095.0f;
}

// scale 0-4095 to -80 through +40 millivolts
float potentiometer_voltage(uint32_t raw) {
  if (raw > 4095U) raw = 4095U;
  return -80.0f + 120.0f * (float)raw / 4095.0f;
}
