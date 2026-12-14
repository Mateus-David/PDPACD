/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    stm32g4xx_it.c
  * @brief   Interrupt Service Routines.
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

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "stm32g4xx_it.h"
#include "State_Machine.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN TD */

/* USER CODE END TD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define MA_SHIFT   3
#define MA_N       (1U << MA_SHIFT)
#define OUT_SHIFT  (MA_SHIFT + 4)        // +4 para converter 12 -> 8 bits

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */
uint8_t  ma_ready = 0;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void MovAvg_Init(volatile MovAvg_t *m, uint16_t first_sample)
{
    for (uint32_t i = 0; i < MA_N; i++) m->buf[i] = first_sample;
    m->sum = (uint32_t)first_sample * MA_N;
    m->idx = 0;
}

inline uint8_t MovAvg_Update(volatile MovAvg_t *m, uint16_t x)
{
    m->sum -= m->buf[m->idx];
    m->sum += x;
    m->buf[m->idx] = x;
    m->idx = (m->idx + 1U) & (MA_N - 1U);

    uint32_t y = (m->sum + (1UL << (OUT_SHIFT - 1))) >> OUT_SHIFT;  // arredonda
    return (y > 255U) ? 255U : (uint8_t)y;                          // satura
}
/* USER CODE END 0 */

/* External variables --------------------------------------------------------*/
extern DMA_HandleTypeDef hdma_adc1;
extern FDCAN_HandleTypeDef hfdcan2;
extern TIM_HandleTypeDef htim2;
extern TIM_HandleTypeDef htim3;
extern TIM_HandleTypeDef htim7;
/* USER CODE BEGIN EV */
extern volatile InputSignals input_signals;
extern State_t current_state;
extern volatile int flag;
extern volatile MovAvg_t moving_average[2];
extern volatile uint16_t adc_dma_buf[2];
/* USER CODE END EV */

/******************************************************************************/
/*           Cortex-M4 Processor Interruption and Exception Handlers          */
/******************************************************************************/
/**
  * @brief This function handles Non maskable interrupt.
  */
void NMI_Handler(void)
{
  /* USER CODE BEGIN NonMaskableInt_IRQn 0 */

  /* USER CODE END NonMaskableInt_IRQn 0 */
  /* USER CODE BEGIN NonMaskableInt_IRQn 1 */
   while (1)
  {
  }
  /* USER CODE END NonMaskableInt_IRQn 1 */
}

/**
  * @brief This function handles Hard fault interrupt.
  */
void HardFault_Handler(void)
{
  /* USER CODE BEGIN HardFault_IRQn 0 */

  /* USER CODE END HardFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_HardFault_IRQn 0 */
    /* USER CODE END W1_HardFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Memory management fault.
  */
void MemManage_Handler(void)
{
  /* USER CODE BEGIN MemoryManagement_IRQn 0 */

  /* USER CODE END MemoryManagement_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_MemoryManagement_IRQn 0 */
    /* USER CODE END W1_MemoryManagement_IRQn 0 */
  }
}

/**
  * @brief This function handles Prefetch fault, memory access fault.
  */
void BusFault_Handler(void)
{
  /* USER CODE BEGIN BusFault_IRQn 0 */

  /* USER CODE END BusFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_BusFault_IRQn 0 */
    /* USER CODE END W1_BusFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Undefined instruction or illegal state.
  */
void UsageFault_Handler(void)
{
  /* USER CODE BEGIN UsageFault_IRQn 0 */

  /* USER CODE END UsageFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_UsageFault_IRQn 0 */
    /* USER CODE END W1_UsageFault_IRQn 0 */
  }
}

/**
  * @brief This function handles System service call via SWI instruction.
  */
void SVC_Handler(void)
{
  /* USER CODE BEGIN SVCall_IRQn 0 */

  /* USER CODE END SVCall_IRQn 0 */
  /* USER CODE BEGIN SVCall_IRQn 1 */

  /* USER CODE END SVCall_IRQn 1 */
}

/**
  * @brief This function handles Debug monitor.
  */
void DebugMon_Handler(void)
{
  /* USER CODE BEGIN DebugMonitor_IRQn 0 */

  /* USER CODE END DebugMonitor_IRQn 0 */
  /* USER CODE BEGIN DebugMonitor_IRQn 1 */

  /* USER CODE END DebugMonitor_IRQn 1 */
}

/**
  * @brief This function handles Pendable request for system service.
  */
void PendSV_Handler(void)
{
  /* USER CODE BEGIN PendSV_IRQn 0 */

  /* USER CODE END PendSV_IRQn 0 */
  /* USER CODE BEGIN PendSV_IRQn 1 */

  /* USER CODE END PendSV_IRQn 1 */
}

/**
  * @brief This function handles System tick timer.
  */
void SysTick_Handler(void)
{
  /* USER CODE BEGIN SysTick_IRQn 0 */

  /* USER CODE END SysTick_IRQn 0 */
  HAL_IncTick();
  /* USER CODE BEGIN SysTick_IRQn 1 */

  /* USER CODE END SysTick_IRQn 1 */
}

/******************************************************************************/
/* STM32G4xx Peripheral Interrupt Handlers                                    */
/* Add here the Interrupt Handlers for the used peripherals.                  */
/* For the available peripheral interrupt handler names,                      */
/* please refer to the startup file (startup_stm32g4xx.s).                    */
/******************************************************************************/

/**
  * @brief This function handles EXTI line1 interrupt.
  */
void EXTI1_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI1_IRQn 0 */
    __HAL_GPIO_EXTI_CLEAR_IT(SAFETY_OK_Pin);

  input_signals.safety_ok = HAL_GPIO_ReadPin(SAFETY_OK_GPIO_Port, SAFETY_OK_Pin);

	  if(input_signals.safety_ok == 1){
		  HAL_TIM_Base_Start_IT(&htim2);
		  HAL_TIM_OC_Start_IT(&htim2, TIM_CHANNEL_1);
	  }

  //Verificar plausibilidade
	  __HAL_TIM_SET_COUNTER(&htim3, 0);
	  HAL_TIM_Base_Start_IT(&htim3);

  return; // Exit the interrupt handler early to avoid calling HAL_GPIO_EXTI_IRQHandler
  /* USER CODE END EXTI1_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(SAFETY_OK_Pin);
  /* USER CODE BEGIN EXTI1_IRQn 1 */

  /* USER CODE END EXTI1_IRQn 1 */
}

/**
  * @brief This function handles EXTI line4 interrupt.
  */
void EXTI4_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI4_IRQn 0 */
    __HAL_GPIO_EXTI_CLEAR_IT(BUS_CHARGED_Pin);

    input_signals.bus_charged = HAL_GPIO_ReadPin(BUS_CHARGED_GPIO_Port, BUS_CHARGED_Pin);

    //Verificar plausibilidade
    	  __HAL_TIM_SET_COUNTER(&htim3, 0);
    	  HAL_TIM_Base_Start_IT(&htim3);
    	  return;
  /* USER CODE END EXTI4_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(BUS_CHARGED_Pin);
  /* USER CODE BEGIN EXTI4_IRQn 1 */

  /* USER CODE END EXTI4_IRQn 1 */
}

/**
  * @brief This function handles DMA1 channel1 global interrupt.
  */
void DMA1_Channel1_IRQHandler(void)
{
  /* USER CODE BEGIN DMA1_Channel1_IRQn 0 */

  /* USER CODE END DMA1_Channel1_IRQn 0 */
  HAL_DMA_IRQHandler(&hdma_adc1);
  /* USER CODE BEGIN DMA1_Channel1_IRQn 1 */

  /* USER CODE END DMA1_Channel1_IRQn 1 */
}

/**
  * @brief This function handles EXTI line[9:5] interrupts.
  */
void EXTI9_5_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI9_5_IRQn 0 */
	if (__HAL_GPIO_EXTI_GET_IT(IMD_LED_Pin) != 0x00u)
	  {
	    __HAL_GPIO_EXTI_CLEAR_IT(IMD_LED_Pin);
	    input_signals.imd_led = HAL_GPIO_ReadPin(IMD_LED_GPIO_Port, IMD_LED_Pin);
	  }

	if (__HAL_GPIO_EXTI_GET_IT(BMS_LED_Pin) != 0x00u)
		  {
		    __HAL_GPIO_EXTI_CLEAR_IT(BMS_LED_Pin);
		    input_signals.imd_led = HAL_GPIO_ReadPin(BMS_LED_GPIO_Port, BMS_LED_Pin);
		  }

	return;


  /* USER CODE END EXTI9_5_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(IMD_LED_Pin);
  HAL_GPIO_EXTI_IRQHandler(BMS_LED_Pin);
  /* USER CODE BEGIN EXTI9_5_IRQn 1 */

  /* USER CODE END EXTI9_5_IRQn 1 */
}

/**
  * @brief This function handles TIM2 global interrupt.
  */
void TIM2_IRQHandler(void)
{
  /* USER CODE BEGIN TIM2_IRQn 0 */
  /* USER CODE END TIM2_IRQn 0 */
  HAL_TIM_IRQHandler(&htim2);
  /* USER CODE BEGIN TIM2_IRQn 1 */

  /* USER CODE END TIM2_IRQn 1 */
}

/**
  * @brief This function handles TIM3 global interrupt.
  */
void TIM3_IRQHandler(void)
{
  /* USER CODE BEGIN TIM3_IRQn 0 */
	TIM3->SR &= ~TIM_SR_UIF;
	flag =1;
	//Inverter a lógica
	input_signals.airMinus_state =(HAL_GPIO_ReadPin(AIR_N_AUX_GPIO_Port, AIR_N_AUX_Pin))?0:1;
	input_signals.airPlus_state =(HAL_GPIO_ReadPin(AIR_P_AUX_GPIO_Port, AIR_P_AUX_Pin))?0:1;

	uint8_t air_plus_command = (input_signals.safety_ok  & input_signals.bus_charged)?1:0;
	input_signals.air_plausibility = ((input_signals.airPlus_state == air_plus_command) & (input_signals.airMinus_state == input_signals.safety_ok))?1:0;
	HAL_TIM_Base_Stop_IT(&htim3);
	return;
  /* USER CODE END TIM3_IRQn 0 */
  HAL_TIM_IRQHandler(&htim3);
  /* USER CODE BEGIN TIM3_IRQn 1 */

  /* USER CODE END TIM3_IRQn 1 */
}

/**
  * @brief This function handles EXTI line[15:10] interrupts.
  */
void EXTI15_10_IRQHandler(void)
{
  /* USER CODE BEGIN EXTI15_10_IRQn 0 */

  /* USER CODE END EXTI15_10_IRQn 0 */
  HAL_GPIO_EXTI_IRQHandler(BUS_CHARGED_HIGH_LIMIT_Pin);
  /* USER CODE BEGIN EXTI15_10_IRQn 1 */

  /* USER CODE END EXTI15_10_IRQn 1 */
}

/**
  * @brief This function handles TIM7 global interrupt, DAC2 and DAC4 channel underrun error interrupts.
  */
void TIM7_DAC_IRQHandler(void)
{
  /* USER CODE BEGIN TIM7_DAC_IRQn 0 */

  /* USER CODE END TIM7_DAC_IRQn 0 */
  HAL_TIM_IRQHandler(&htim7);
  /* USER CODE BEGIN TIM7_DAC_IRQn 1 */

  /* USER CODE END TIM7_DAC_IRQn 1 */
}

/**
  * @brief This function handles FDCAN2 interrupt 0.
  */
void FDCAN2_IT0_IRQHandler(void)
{
  /* USER CODE BEGIN FDCAN2_IT0_IRQn 0 */

  /* USER CODE END FDCAN2_IT0_IRQn 0 */
  HAL_FDCAN_IRQHandler(&hfdcan2);
  /* USER CODE BEGIN FDCAN2_IT0_IRQn 1 */

  /* USER CODE END FDCAN2_IT0_IRQn 1 */
}

/* USER CODE BEGIN 1 */

// Chamado na ISR do DMA a cada conversão (2 kHz)
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    //if (hadc->Instance != ADC1) return;

    if (!ma_ready) {
        for (uint32_t i = 0; i < 2; i++)
            MovAvg_Init(&moving_average[i], adc_dma_buf[i]);
        ma_ready = 1;
    }

    input_signals.dc_bus_ref = MovAvg_Update(&moving_average[0], adc_dma_buf[0]);
    input_signals.bat_sensing = MovAvg_Update(&moving_average[1], adc_dma_buf[1]);
}




/* USER CODE END 1 */
