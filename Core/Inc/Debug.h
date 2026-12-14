/**
 ******************************************************************************
 * @file    Debug.h
 * @brief   Funções de depuração: logs com timestamp, nomes legíveis de
 *          estados/erros, dump periódico das entradas e log de quadros CAN.
 *
 * Saída padrão: ITM/SWO (printf -> __io_putchar -> ITM_SendChar).
 * Para visualizar no STM32CubeIDE:
 *   Debug Configurations > Debugger > Serial Wire Viewer (SWV) > Enable,
 *   Core Clock = 64 MHz; depois Window > Show View > SWV > SWV ITM Data
 *   Console, habilitar a porta 0 e clicar em "Start Trace".
 *
 * Com DEBUG_MODE = 0 todas as funções viram stubs vazios e o macro DBG_LOG
 * desaparece do binário: nenhum custo em Release.
 ******************************************************************************
 */

#ifndef INC_DEBUG_H_
#define INC_DEBUG_H_

#include <stdint.h>
#include "app_config.h"
#include "Inputs.h"
#include "State_Machine.h"

/** Direção de um quadro CAN para o log. */
typedef enum { DBG_CAN_TX = 0, DBG_CAN_RX = 1, DBG_CAN_DROP = 2 } DebugCanDir_t;

#if DEBUG_MODE

/** printf com timestamp em ms e quebra de linha. Ex.: DBG_LOG("x=%d", x); */
#define DBG_LOG(...)  Debug_Log(__VA_ARGS__)

void Debug_Log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#else

#define DBG_LOG(...)  ((void)0)

#endif

/**
 * @brief Imprime o banner de boot (versão, data de build) e a causa do último
 *        reset (pino, power-on, watchdog, software...). Limpa os flags de reset.
 */
void Debug_Init(void);

/** @brief Loga uma transição de estado, com o motivo quando for ERROR. */
void Debug_LogTransition(State_t from, State_t to);

/** @brief Lista por nome todos os erros presentes na máscara. */
void Debug_LogErrors(uint16_t error_mask);

/** @brief Imprime todas as entradas filtradas, o estado e a plausibilidade. */
void Debug_DumpInputs(const Inputs_t *in);

/**
 * @brief Chamar a cada tick: imprime Debug_DumpInputs() a cada
 *        DEBUG_DUMP_PERIOD_MS e loga mudanças nas entradas digitais.
 */
void Debug_Periodic(const Inputs_t *in, uint32_t now_ms);

/** @brief Loga um quadro CAN (somente se DEBUG_CAN_VERBOSE = 1, exceto DROP). */
void Debug_LogCanFrame(DebugCanDir_t dir, uint32_t id, const uint8_t *data, uint8_t len);

#endif /* INC_DEBUG_H_ */
