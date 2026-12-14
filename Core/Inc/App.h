/**
 ******************************************************************************
 * @file    App.h
 * @brief   Camada de aplicação da PDP 2027: integra entradas, máquina de
 *          estados, saídas (UC_FAULT e LEDs), CAN e debug.
 *
 * Mantém o main.c gerado pelo CubeMX enxuto: ele só chama App_Init() uma vez
 * e App_Loop() dentro do while(1). Assim, regenerar o código pelo .ioc não
 * apaga a lógica da aplicação.
 *
 * Mapa de temporização:
 *   SysTick 1 kHz  -> base de tempo (HAL_GetTick) do laço principal
 *   TIM6    2 kHz  -> gatilho (TRGO) do ADC1 (DC_BUS_REF e BAT_SENSING)
 *   TIM7    10 Hz  -> envio das mensagens CAN periódicas
 *   TIM2 / TIM3    -> configurados no .ioc, NÃO utilizados (ver README/TODO)
 ******************************************************************************
 */

#ifndef INC_APP_H_
#define INC_APP_H_

#include "main.h"
#include "app_config.h"

/** @brief Inicializa todos os módulos. Chamar após as funções MX_xxx_Init(). */
void App_Init(void);

/** @brief Uma iteração do laço principal. Chamar continuamente no while(1). */
void App_Loop(void);

/**
 * @brief Estado seguro para falhas fatais: força o UC_FAULT para o nível de
 *        falha e acende os três LEDs de status (código "HAL error/exceção").
 *        Escreve direto nos registradores: seguro em Error_Handler() e nos
 *        handlers de exceção (HardFault etc.), mesmo sem interrupções.
 */
static inline void App_FatalSafeState(void)
{
#if UC_FAULT_FAULT_LEVEL
    UC_FAULT_GPIO_Port->BSRR = (uint32_t)UC_FAULT_Pin;
#else
    UC_FAULT_GPIO_Port->BRR = (uint32_t)UC_FAULT_Pin;
#endif
    STATUS_LED_1_GPIO_Port->BSRR = (uint32_t)STATUS_LED_1_Pin;
    STATUS_LED_2_GPIO_Port->BSRR = (uint32_t)STATUS_LED_2_Pin;
    STATUS_LED_3_GPIO_Port->BSRR = (uint32_t)STATUS_LED_3_Pin;
}

/**
 * @brief Tratamento do HAL error, chamado por Error_Handler() com as
 *        interrupções desligadas. Entra no estado seguro, loga a falha e passa
 *        para CAN_HalErrorLoop(): aviso PDP_HAL_ERROR periódico e espera pelo
 *        comando de reset remoto. Nunca retorna.
 * @param caller_pc Endereço de quem chamou Error_Handler().
 */
void App_HalErrorHandler(uint32_t caller_pc) __attribute__((noreturn));

#endif /* INC_APP_H_ */
