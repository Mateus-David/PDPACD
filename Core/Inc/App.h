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
 * @brief Força o UC_FAULT para o nível de falha escrevendo direto no registrador.
 *        Seguro para uso em Error_Handler() e nos handlers de exceção
 *        (HardFault etc.), mesmo com interrupções desabilitadas.
 */
static inline void App_ForceFaultOutput(void)
{
#if UC_FAULT_FAULT_LEVEL
    UC_FAULT_GPIO_Port->BSRR = (uint32_t)UC_FAULT_Pin;
#else
    UC_FAULT_GPIO_Port->BRR = (uint32_t)UC_FAULT_Pin;
#endif
}

#endif /* INC_APP_H_ */
