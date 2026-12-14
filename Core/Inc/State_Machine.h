/**
 ******************************************************************************
 * @file    State_Machine.h
 * @brief   Máquina de estados da PDP 2027 e sistema de plausibilidade das AIRs.
 *
 * Estados (ver docs/especificacao_firmware_pdp_2027.md, seção 2):
 *
 *   SETUP ──ok──> SAFETY_OFF ──SAFETY_OK──> PRECHARGE ──BUS_CHARGED──> RUNNING
 *     │               ^   ^   │                │                         │
 *     │               │   │   └─HV_ON > 5 s─┐  │                         │
 *     │               │   └────SAFETY_OK=0──┼──┘                         │
 *     │               └──────SAFETY_OK=0 / BUS_CHARGED=0 / BMS / IMD─────┘
 *     │                                     v
 *     └─falha──> ERROR  <── plausibilidade / shutdown via CAN / pré-carga / descarga
 *                         (de qualquer estado; só sai com reset do MCU, que
 *                          também pode ser pedido via CAN)
 *
 * UC_FAULT fica em FALHA em SETUP e ERROR e sem falha nos demais estados.
 *
 * Este módulo é "puro": não acessa a HAL nem periféricos. Ele recebe o retrato
 * das entradas (Inputs_t) e o tempo atual e decide o próximo estado. As saídas
 * físicas (UC_FAULT, LEDs, CAN) são aplicadas por App.c a partir dos getters.
 * Isso permite testar a lógica no PC (ver tests/test_state_machine.c).
 ******************************************************************************
 */

#ifndef INC_STATE_MACHINE_H_
#define INC_STATE_MACHINE_H_

#include <stdint.h>
#include "Inputs.h"

/** Estados da máquina. O valor numérico é o transmitido via CAN. */
typedef enum {
    STATE_SETUP      = 0,   /**< Verificações iniciais após energizar.     */
    STATE_SAFETY_OFF = 1,   /**< Ocioso, aguardando a master switch.       */
    STATE_PRECHARGE  = 2,   /**< Pré-carga dos capacitores do inversor.    */
    STATE_RUNNING    = 3,   /**< Pronto para rodar.                        */
    STATE_ERROR      = 4,   /**< Falha crítica: shutdown aberto (latched). */
    STATE_COUNT
} State_t;

/**
 * Códigos de erro. Cada código é um bit da máscara de erros (bit = código - 1),
 * o que permite reportar várias falhas simultâneas na mesma mensagem CAN.
 */
typedef enum {
    ERROR_NONE                = 0,
    ERROR_BAT_SENSING_LOW     = 1,  /**< Setup: BAT_SENSING abaixo do limiar.            */
    ERROR_DC_CONNECT_OFF      = 2,  /**< Setup: conector do inversor desconectado.       */
    ERROR_AIR_CLOSED_AT_SETUP = 3,  /**< Setup: alguma AIR fechada (possível solda).     */
    ERROR_PLAUS_AIR_MINUS     = 4,  /**< AIR- diverge de SAFETY_OK por > PLAUS_DELAY_MS. */
    ERROR_PLAUS_AIR_PLUS      = 5,  /**< AIR+ diverge do esperado por > PLAUS_DELAY_MS.  */
    ERROR_PRECHARGE_SLOW      = 6,  /**< Em 5 s DC_BUS_REF < 50% de BAT_SENSING.         */
    ERROR_PRECHARGE_TIMEOUT   = 7,  /**< Em 10 s BUS_CHARGED não subiu.                  */
    ERROR_CAN_SHUTDOWN        = 8,  /**< Recebida mensagem CAN de shutdown.              */
    ERROR_ADC_NOT_READY       = 9,  /**< Setup: ADC sem amostras após o tempo de espera. */
    ERROR_INTERNAL            = 10, /**< Estado inválido / falha interna do firmware.    */
    ERROR_SAFETY_OK_AT_SETUP  = 11, /**< Setup: SAFETY_OK alto com UC_FAULT em falha.    */
    ERROR_DISCHARGE_TIMEOUT   = 12, /**< SAFETY_OFF: HV_ON alto por > DISCHARGE_TIMEOUT. */
    ERROR_COUNT
} ErrorCode_t;

/** Converte um código de erro em bit da máscara. */
#define ERROR_BIT(code)   ((uint16_t)(1U << ((code) - 1U)))

/** Estado da verificação de plausibilidade de uma contatora. */
typedef struct {
    uint8_t  expected_closed;   /**< Estado esperado pela regra.                 */
    uint8_t  mismatch;          /**< 1 = estado real diverge do esperado agora.  */
    uint32_t mismatch_since_ms; /**< Início da divergência atual.               */
} AirPlaus_t;

/**
 * @brief Inicializa a máquina no estado SETUP.
 * @param now_ms Tempo atual em ms.
 */
void SM_Init(uint32_t now_ms);

/**
 * @brief Executa um passo da máquina de estados.
 * @param in     Retrato filtrado das entradas.
 * @param now_ms Tempo atual em ms (contador livre, overflow tratado).
 * @return Estado após o passo.
 * @note  Chamar a cada APP_TICK_MS.
 */
State_t SM_Run(const Inputs_t *in, uint32_t now_ms);

/**
 * @brief Solicita a ida para ERROR na próxima execução (ex.: shutdown via CAN).
 * @param code Código de erro a registrar.
 */
void SM_RequestFault(ErrorCode_t code);

/* --- Getters (usados por App.c, CAN.c e Debug.c) --- */

State_t     SM_GetState(void);
State_t     SM_GetPreviousState(void);
uint32_t    SM_GetTimeInState(uint32_t now_ms);
uint16_t    SM_GetErrorMask(void);        /**< Todos os erros acumulados.            */
ErrorCode_t SM_GetFirstError(void);       /**< Primeiro erro (causa raiz provável).  */
State_t     SM_GetFaultState(void);       /**< Estado em que a falha ocorreu.        */
uint8_t     SM_IsFaultOutputActive(void); /**< 1 = UC_FAULT deve abrir o shutdown.   */
uint8_t     SM_IsWaitingBmsImd(void);     /**< 1 = Setup aguardando BMS/IMD limpar.  */
uint8_t     SM_IsRemoteResetAllowed(void);/**< 1 = reset via CAN aceito no estado atual. */
const AirPlaus_t *SM_GetPlausAirMinus(void);
const AirPlaus_t *SM_GetPlausAirPlus(void);

/* --- Nomes legíveis (debug) --- */

const char *SM_StateName(State_t state);
const char *SM_ErrorName(ErrorCode_t code);

#endif /* INC_STATE_MACHINE_H_ */
