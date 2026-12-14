/**
 ******************************************************************************
 * @file    Leds.h
 * @brief   LEDs de status da placa e código de piscadas.
 *
 * Cada LED tem uma função fixa:
 *
 *   STATUS_LED_1 (PA9)  - VIDA: pisca a 1 Hz enquanto o firmware roda.
 *                         Parado (aceso ou apagado) = firmware travado.
 *
 *   STATUS_LED_2 (PA8)  - ALTA TENSÃO no inversor:
 *                           apagado ........ sem HV (HV_ON = 0)
 *                           pisca 1 Hz ..... HV presente fora de operação
 *                                            (SETUP, SAFETY_OFF ou ERROR):
 *                                            barramento ainda descarregando
 *                           pisca 4 Hz ..... PRECHARGE
 *                           aceso .......... RUNNING
 *
 *   STATUS_LED_3 (PB15) - FALHA:
 *                           apagado ........ sem falha
 *                           aceso .......... SETUP (UC_FAULT em falha enquanto verifica)
 *                           pisca 4 Hz ..... BMS ou IMD acusando falha
 *                           código N ....... ERROR: N piscadas (250 ms aceso /
 *                                            250 ms apagado), pausa de 1,5 s e
 *                                            repete. N = primeiro erro (ErrorCode_t)
 *
 *   Os três acesos fixos = HAL error ou exceção (HardFault etc.). Nesse caso o
 *   LED1 também para de piscar.
 *
 * Tabela de códigos de erro (N piscadas do LED3):
 *    1 BAT_SENSING_LOW        5 PLAUS_AIR_PLUS        9 ADC_NOT_READY
 *    2 DC_CONNECT_OFF         6 PRECHARGE_SLOW       10 INTERNAL
 *    3 AIR_CLOSED_AT_SETUP    7 PRECHARGE_TIMEOUT    11 SAFETY_OK_AT_SETUP
 *    4 PLAUS_AIR_MINUS        8 CAN_SHUTDOWN         12 DISCHARGE_TIMEOUT
 ******************************************************************************
 */

#ifndef INC_LEDS_H_
#define INC_LEDS_H_

#include <stdint.h>
#include "Inputs.h"
#include "State_Machine.h"

/** @brief Atualiza os três LEDs de status. Chamar a cada tick. */
void Leds_Update(State_t state, const Inputs_t *in, uint32_t now_ms);

/** @brief Nível do LED (0/1) para o código de N piscadas no instante now_ms. */
uint8_t Leds_BlinkCode(uint8_t n, uint32_t now_ms);

#endif /* INC_LEDS_H_ */
