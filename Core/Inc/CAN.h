/*
 * CAN.h
 *
 *  Created on: 22 de out. de 2026
 *      Author: padil
 */

#ifndef INC_CAN_H_
#define INC_CAN_H_

#include "main.h"
#include <stdint.h>
#include "State_Machine.h"


// CAN Ids definition
#define ERROR_CAN_ID   0x321
#define STATE_CAN_ID   0x322
#define INPUTS1_CAN_ID 0x323
#define INPUTS2_CAN_ID 0x324

// ID aceito na recepção (filtro Rx) - ajuste conforme a sua rede
#define RX_CAN_ID      0x321

// Tamanho (em bytes) de cada mensagem - ajuste conforme o seu protocolo
#define ERROR_CAN_LEN   5
#define STATE_CAN_LEN   1
#define INPUTS1_CAN_LEN 8
#define INPUTS2_CAN_LEN 8

// Exported variables -------------------------------------------------------------*/
extern FDCAN_HandleTypeDef hfdcan1;

extern FDCAN_TxHeaderTypeDef Error_TxHeader;
extern FDCAN_TxHeaderTypeDef State_TxHeader;
extern FDCAN_TxHeaderTypeDef Inputs1_TxHeader;
extern FDCAN_TxHeaderTypeDef Inputs2_TxHeader;

extern FDCAN_RxHeaderTypeDef CAN_RxHeader;
extern uint8_t               CAN_RxData[8];
extern volatile uint8_t      CAN_RxFlag;     // 1 = nova mensagem recebida

// Exported functions -------------------------------------------------------------*/
void CAN_Init(void);
HAL_StatusTypeDef CAN_SendError(const uint8_t *error_code, uint8_t len);
HAL_StatusTypeDef CAN_SendState(State_t state);
HAL_StatusTypeDef CAN_SendInputs1(const uint8_t data[INPUTS1_CAN_LEN]);
HAL_StatusTypeDef CAN_SendInputs2(const uint8_t data[INPUTS2_CAN_LEN]);

#endif /* INC_CAN_H_ */
