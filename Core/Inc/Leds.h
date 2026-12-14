/**
 ******************************************************************************
 * @file    Leds.h
 * @brief   LEDs de status da placa. CÓDIGO PROVISÓRIO: a especificação ainda
 *          não define o padrão de piscadas ("A definir").
 *
 * Padrão provisório:
 *   STATUS_LED_1 (PA9)  - heartbeat 1 Hz: firmware rodando.
 *   STATUS_LED_2 (PA8)  - apagado em SETUP/SAFETY_OFF, pisca 4 Hz em
 *                         PRECHARGE, aceso em RUNNING.
 *   STATUS_LED_3 (PB15) - aceso em ERROR; pisca 4 Hz quando BMS ou IMD
 *                         acusam falha (inclusive Setup aguardando BMS/IMD).
 ******************************************************************************
 */

#ifndef INC_LEDS_H_
#define INC_LEDS_H_

#include <stdint.h>
#include "Inputs.h"
#include "State_Machine.h"

/** @brief Atualiza os três LEDs de status. Chamar a cada tick. */
void Leds_Update(State_t state, const Inputs_t *in, uint32_t now_ms);

#endif /* INC_LEDS_H_ */
