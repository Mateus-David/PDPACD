/**
 ******************************************************************************
 * @file    App.c
 * @brief   Camada de aplicação da PDP 2027 (ver App.h).
 *
 * Ordem de execução a cada tick de APP_TICK_MS (1 ms):
 *   1. Inputs_Update()  - amostra e filtra as entradas;
 *   2. CAN_Process()    - trata quadros recebidos (ex.: shutdown) antes da
 *                         máquina de estados, para que o pedido valha já neste tick;
 *   3. SM_Run()         - decide o próximo estado;
 *   4. saídas           - UC_FAULT (reescrito todo tick) e LEDs;
 *   5. eventos          - em transição: mensagem de estado (e de erro) e log.
 * Fora do tick, CAN_Process() continua esvaziando a fila de TX.
 ******************************************************************************
 */

#include "App.h"
#include "Inputs.h"
#include "State_Machine.h"
#include "CAN.h"
#include "Leds.h"
#include "Debug.h"

extern TIM_HandleTypeDef htim7;

static uint32_t s_last_tick_ms;

/** Aplica o UC_FAULT de acordo com o estado da máquina. */
static void apply_fault_output(void)
{
    uint8_t fault = SM_IsFaultOutputActive();
    uint8_t level = fault ? UC_FAULT_FAULT_LEVEL : !UC_FAULT_FAULT_LEVEL;

    HAL_GPIO_WritePin(UC_FAULT_GPIO_Port, UC_FAULT_Pin,
                      level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/** Ações executadas uma única vez em cada transição de estado. */
static void on_transition(State_t from, State_t to, uint32_t now_ms)
{
    Debug_LogTransition(from, to);

    /* Mensagem de estado imediata (além da periódica). */
    CAN_SendState(now_ms);
    if (to == STATE_ERROR) {
        CAN_SendError();
    }
}

void App_Init(void)
{
    uint32_t now = HAL_GetTick();

    Debug_Init();
    Inputs_Init();
    SM_Init(now);
    apply_fault_output();
    CAN_Init();

    /* TIM7: interrupção de 10 Hz para as mensagens periódicas. */
    if (HAL_TIM_Base_Start_IT(&htim7) != HAL_OK) {
        Error_Handler();
    }

    /* "Placa iniciou": primeira mensagem de estado (SETUP). */
    CAN_SendState(now);
    DBG_LOG("App iniciada, estado %s", SM_StateName(SM_GetState()));

    s_last_tick_ms = now;
}

void App_Loop(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - s_last_tick_ms) >= APP_TICK_MS) {
        s_last_tick_ms = now;

        Inputs_Update(now);
        const Inputs_t *in = Inputs_Get();

        CAN_Process(now);

        State_t before = SM_GetState();
        State_t after  = SM_Run(in, now);

        apply_fault_output();
        Leds_Update(after, in, now);

        if (after != before) {
            on_transition(before, after, now);
        }

        Debug_Periodic(in, now);
    }

    CAN_Process(now);
}

void App_HalErrorHandler(uint32_t caller_pc)
{
    App_FatalSafeState();
    DBG_LOG("HAL ERROR: Error_Handler() chamado de 0x%08lX (estado %s)",
            (unsigned long)caller_pc, SM_StateName(SM_GetState()));
    CAN_HalErrorLoop(caller_pc, (uint8_t)SM_GetState());
}

/**
 * @brief Callback único da HAL para "period elapsed" de todos os timers.
 *        TIM7 (10 Hz) agenda as mensagens CAN periódicas.
 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM7) {
        CAN_OnPeriodicTick();
    }
}
