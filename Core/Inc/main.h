/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.h
 * @brief          : Header for main.c file.
 *                   This file contains the common defines of the application.
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2024 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32l4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdbool.h>
/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */
extern ADC_HandleTypeDef hadc1;
extern TIM_HandleTypeDef htim2;
extern TIM_HandleTypeDef htim5;
extern UART_HandleTypeDef huart2;
extern SPI_HandleTypeDef hspi2;
/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define BTN_UP_Pin          GPIO_PIN_13
#define BTN_UP_GPIO_Port    GPIOC
#define BTN_UP_EXTI_IRQn    EXTI15_10_IRQn
#define BTN_DWN_Pin         GPIO_PIN_9
#define BTN_DWN_GPIO_Port   GPIOC
#define BTN_DWN_EXTI_IRQn   EXTI9_5_IRQn
#define BTN_L_Pin           GPIO_PIN_0
#define BTN_L_GPIO_Port     GPIOB
#define BTN_L_EXTI_IRQn     EXTI0_IRQn
#define BTN_R_Pin           GPIO_PIN_1
#define BTN_R_GPIO_Port     GPIOC
#define BTN_R_EXTI_IRQn     EXTI1_IRQn
#define BTN_ENTER_Pin       GPIO_PIN_0
#define BTN_ENTER_GPIO_Port GPIOH
#define BTN_ENTER_EXTI_IRQn EXTI0_IRQn
#define LED2_Pin            GPIO_PIN_7
#define LED2_GPIO_Port      GPIOC
#define LED1_Pin            GPIO_PIN_6
#define LED1_GPIO_Port      GPIOB

/* USER CODE BEGIN Private defines */
#define OB_SPI_MOSI_Pin       GPIO_PIN_3
#define OB_SPI_MOSI_GPIO_Port GPIOC
#define OB_SPI_SCK_Pin        GPIO_PIN_13
#define OB_SPI_SCK_GPIO_Port  GPIOB
#define OB_SPI_MISO_Pin       GPIO_PIN_14
#define OB_SPI_MISO_GPIO_Port GPIOB
#define IMU_CS_Pin            GPIO_PIN_12
#define IMU_CS_GPIO_Port      GPIOB
/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
