/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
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
#include "stm32g4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include <stdio.h>
#include <string.h>
/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

typedef struct {
    volatile uint8_t safety_ok;
    volatile uint8_t airPlus_state;
    volatile uint8_t airMinus_state;
    volatile uint8_t air_plausibility;
    // volatile uint8_t bus_charged_high_limit;
    // volatile uint8_t bus_charged_low_limit;
    volatile uint8_t precharge_error;
    volatile uint8_t dc_connect;
    volatile uint8_t dc_bus_ref;
    volatile uint8_t bat_sensing;
    volatile uint8_t hv_on;
    volatile uint8_t bus_charged;
    volatile uint8_t imd_led;
    volatile uint8_t bms_led;
    volatile uint8_t uc_fault;
} InputSignals;

typedef struct {
    uint16_t buf[2];
    uint32_t sum;                        // 4095 * N estoura uint16_t para N > 16
    uint8_t  idx;
} MovAvg_t;


/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define BUS_CHARGED_LOW_LIMIT_Pin GPIO_PIN_13
#define BUS_CHARGED_LOW_LIMIT_GPIO_Port GPIOC
#define DC_CONNECT_Pin GPIO_PIN_14
#define DC_CONNECT_GPIO_Port GPIOC
#define DC_BUS_REF_Pin GPIO_PIN_0
#define DC_BUS_REF_GPIO_Port GPIOA
#define BAT_SENSING_Pin GPIO_PIN_1
#define BAT_SENSING_GPIO_Port GPIOA
#define HV_ON_Pin GPIO_PIN_3
#define HV_ON_GPIO_Port GPIOA
#define BUS_CHARGED_Pin GPIO_PIN_4
#define BUS_CHARGED_GPIO_Port GPIOA
#define BUS_CHARGED_EXTI_IRQn EXTI4_IRQn
#define IMD_LED_Pin GPIO_PIN_5
#define IMD_LED_GPIO_Port GPIOA
#define IMD_LED_EXTI_IRQn EXTI9_5_IRQn
#define BMS_LED_Pin GPIO_PIN_6
#define BMS_LED_GPIO_Port GPIOA
#define BMS_LED_EXTI_IRQn EXTI9_5_IRQn
#define UC_FAULT_Pin GPIO_PIN_7
#define UC_FAULT_GPIO_Port GPIOA
#define AIR_N_AUX_Pin GPIO_PIN_0
#define AIR_N_AUX_GPIO_Port GPIOB
#define SAFETY_OK_Pin GPIO_PIN_1
#define SAFETY_OK_GPIO_Port GPIOB
#define SAFETY_OK_EXTI_IRQn EXTI1_IRQn
#define AIR_P_AUX_Pin GPIO_PIN_2
#define AIR_P_AUX_GPIO_Port GPIOB
#define BUS_CHARGED_HIGH_LIMIT_Pin GPIO_PIN_10
#define BUS_CHARGED_HIGH_LIMIT_GPIO_Port GPIOB
#define BUS_CHARGED_HIGH_LIMIT_EXTI_IRQn EXTI15_10_IRQn
#define STATUS_LED_3_Pin GPIO_PIN_15
#define STATUS_LED_3_GPIO_Port GPIOB
#define STATUS_LED_2_Pin GPIO_PIN_8
#define STATUS_LED_2_GPIO_Port GPIOA
#define STATUS_LED_1_Pin GPIO_PIN_9
#define STATUS_LED_1_GPIO_Port GPIOA

/* USER CODE BEGIN Private defines */

#define BAT_SENSING_THRESHOLD 200
#define MA_SHIFT   3
#define MA_N       (1U << MA_SHIFT)
#define OUT_SHIFT  (MA_SHIFT + 4)        // +4 para converter 12 -> 8 bits
#define DEBUG_MODE 1


#if DEBUG_MODE


#endif
/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
