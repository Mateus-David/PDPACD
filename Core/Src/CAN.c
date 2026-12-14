/*
 * CAN.c
 *
 *  Created on: 22 de out. de 2026
 *      Author: padil
 */

#include "CAN.h"

/* Definição das variáveis (declaradas como extern no CAN.h) */
FDCAN_TxHeaderTypeDef Error_TxHeader;
FDCAN_TxHeaderTypeDef State_TxHeader;
FDCAN_TxHeaderTypeDef Inputs1_TxHeader;
FDCAN_TxHeaderTypeDef Inputs2_TxHeader;

FDCAN_RxHeaderTypeDef CAN_RxHeader;
uint8_t               CAN_RxData[8];
volatile uint8_t      CAN_RxFlag = 0;

/* Converte o número de bytes (0..8) para o código DLC do HAL */
static uint32_t CAN_BytesToDLC(uint8_t len)
{
    switch (len)
    {
        case 0:  return FDCAN_DLC_BYTES_0;
        case 1:  return FDCAN_DLC_BYTES_1;
        case 2:  return FDCAN_DLC_BYTES_2;
        case 3:  return FDCAN_DLC_BYTES_3;
        case 4:  return FDCAN_DLC_BYTES_4;
        case 5:  return FDCAN_DLC_BYTES_5;
        case 6:  return FDCAN_DLC_BYTES_6;
        case 7:  return FDCAN_DLC_BYTES_7;
        default: return FDCAN_DLC_BYTES_8;
    }
}

/* Preenche um header de transmissão CAN clássico (standard ID, data frame) */
static void CAN_PrepareTxHeader(FDCAN_TxHeaderTypeDef *header, uint32_t id, uint8_t len)
{
    header->Identifier          = id;
    header->IdType              = FDCAN_STANDARD_ID;
    header->TxFrameType         = FDCAN_DATA_FRAME;
    header->DataLength          = CAN_BytesToDLC(len);
    header->ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    header->BitRateSwitch       = FDCAN_BRS_OFF;
    header->FDFormat            = FDCAN_CLASSIC_CAN;
    header->TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
    header->MessageMarker       = 0;
}

/* Envio genérico: verifica FIFO livre e enfileira a mensagem */
static HAL_StatusTypeDef CAN_Send(FDCAN_TxHeaderTypeDef *header, uint8_t *data)
{
    if (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) == 0)
    {
        return HAL_BUSY;    // FIFO de transmissão cheio
    }

    return HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, header, data);
}

/* Configura filtros, inicia o periférico, ativa a interrupção de Rx e prepara os headers de Tx */
void CAN_Init(void)
{
    FDCAN_FilterTypeDef sFilterConfig;

    /* Configure Rx filter */
    sFilterConfig.IdType       = FDCAN_STANDARD_ID;
    sFilterConfig.FilterIndex  = 0;
    sFilterConfig.FilterType   = FDCAN_FILTER_MASK;
    sFilterConfig.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
    sFilterConfig.FilterID1    = RX_CAN_ID;
    sFilterConfig.FilterID2    = 0x7FF;
    if (HAL_FDCAN_ConfigFilter(&hfdcan1, &sFilterConfig) != HAL_OK)
    {
        Error_Handler();
    }

    /* Configure global filter:
       Filter all remote frames with STD and EXT ID
       Reject non matching frames with STD ID and EXT ID */
    if (HAL_FDCAN_ConfigGlobalFilter(&hfdcan1, FDCAN_REJECT, FDCAN_REJECT, FDCAN_FILTER_REMOTE, FDCAN_FILTER_REMOTE) != HAL_OK)
    {
        Error_Handler();
    }

    /* Prepare Tx Headers */
    CAN_PrepareTxHeader(&Error_TxHeader,   ERROR_CAN_ID,   ERROR_CAN_LEN);
    CAN_PrepareTxHeader(&State_TxHeader,   STATE_CAN_ID,   STATE_CAN_LEN);
    CAN_PrepareTxHeader(&Inputs1_TxHeader, INPUTS1_CAN_ID, INPUTS1_CAN_LEN);
    CAN_PrepareTxHeader(&Inputs2_TxHeader, INPUTS2_CAN_ID, INPUTS2_CAN_LEN);

    /* Start the FDCAN module */
    if (HAL_FDCAN_Start(&hfdcan1) != HAL_OK)
    {
        Error_Handler();
    }

    /* Ativa interrupção de nova mensagem no Rx FIFO0 */
    if (HAL_FDCAN_ActivateNotification(&hfdcan1, FDCAN_IT_RX_FIFO0_NEW_MESSAGE, 0) != HAL_OK)
    {
        Error_Handler();
    }
}

/* Mensagem de erro: 2 bytes, código em big-endian (MSB primeiro) */
HAL_StatusTypeDef CAN_SendError(const uint8_t *error_code, uint8_t len)
{
    uint8_t data[ERROR_CAN_LEN] = {0};

    if (error_code == NULL) {
        return HAL_ERROR;
    }
    if (len > ERROR_CAN_LEN) {
        len = ERROR_CAN_LEN;   // trunca em vez de estourar o buffer
    }

    memcpy(data, error_code, len);

#if DEBUG_MODE
    printf("###### CAN SEND ERROR ######\n");
    for (uint8_t j = 0; j < len; j++) {
        printf("CAN SEND: ERROR %d %d\r\n", error_code[j], j);
    }
    printf("###### ###### ######\n");
    return HAL_OK;
#else
    return CAN_Send(&Error_TxHeader, data);
#endif
}

/* Mensagem de estado: 1 byte */
HAL_StatusTypeDef CAN_SendState(State_t state)
{
    uint8_t data[STATE_CAN_LEN];

    data[0] = state;

	#if DEBUG_MODE
    printf("###### CAN SEND STATE ######\n");

    static const char * const STATE_NAMES[] = {
        [STATE_INIT]      = "SETUP",
        [STATE_IDLE] = "SAFETY_OFF",
        [STATE_PRECHARGE]  = "PRECHARGE",
        [STATE_RUN]    = "RUNNING",
        [STATE_FAULT]      = "ERROR",
    };

    printf("CAN SEND: %s\r\n", STATE_NAMES[state]);
    printf("###### ###### ######\n");

    return HAL_OK;
    #endif
    return CAN_Send(&State_TxHeader, data);
}

/* Mensagem de entradas 1: 8 bytes */
HAL_StatusTypeDef CAN_SendInputs1(const uint8_t data[INPUTS1_CAN_LEN])
{
    uint8_t buf[INPUTS1_CAN_LEN];

    for (uint8_t i = 0; i < INPUTS1_CAN_LEN; i++)
    {
        buf[i] = data[i];
    }

    return CAN_Send(&Inputs1_TxHeader, buf);
}

/* Mensagem de entradas 2: 8 bytes */
HAL_StatusTypeDef CAN_SendInputs2(const uint8_t data[INPUTS2_CAN_LEN])
{
    uint8_t buf[INPUTS2_CAN_LEN];

    for (uint8_t i = 0; i < INPUTS2_CAN_LEN; i++)
    {
        buf[i] = data[i];
    }

    return CAN_Send(&Inputs2_TxHeader, buf);
}

/* Callback de recepção (chamado pelo HAL na interrupção do Rx FIFO0) */
void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t RxFifo0ITs)
{
    if ((RxFifo0ITs & FDCAN_IT_RX_FIFO0_NEW_MESSAGE) != RESET)
    {
        if (HAL_FDCAN_GetRxMessage(hfdcan, FDCAN_RX_FIFO0, &CAN_RxHeader, CAN_RxData) == HAL_OK)
        {
            CAN_RxFlag = 1;
        }
        else
        {
            Error_Handler();
        }
    }
}
