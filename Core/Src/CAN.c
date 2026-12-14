/**
 ******************************************************************************
 * @file    CAN.c
 * @brief   Implementação da comunicação CAN da PDP (ver CAN.h).
 ******************************************************************************
 */

#include "CAN.h"
#include "main.h"
#include "app_config.h"
#include "Inputs.h"
#include "State_Machine.h"
#include "Debug.h"

/* Handle gerado pelo CubeMX em main.c (PB12/PB13 pertencem ao FDCAN2). */
extern FDCAN_HandleTypeDef hfdcan2;
#define CAN_HANDLE (&hfdcan2)

/* -------------------------------------------------------------------------- */
/*  Tipos e variáveis privadas                                                */
/* -------------------------------------------------------------------------- */

/** Quadro CAN clássico armazenado nas filas em software. */
typedef struct {
    uint32_t id;
    uint8_t  len;
    uint8_t  data[8];
} CanFrame_t;

/* Fila de TX: produzida e consumida apenas no laço principal. */
static CanFrame_t s_tx_queue[CAN_TX_QUEUE_LEN];
static uint8_t    s_tx_head;   /* Próxima posição livre.       */
static uint8_t    s_tx_tail;   /* Próximo quadro a enviar.     */

/* Fila de RX: produzida na ISR, consumida no laço principal (SPSC). */
static CanFrame_t       s_rx_queue[CAN_RX_QUEUE_LEN];
static volatile uint8_t s_rx_head;
static volatile uint8_t s_rx_tail;

static volatile uint8_t s_periodic_due;     /* Marcado pelo TIM7.          */
static uint8_t          s_shutdown_received;
static uint8_t          s_reset_pending;     /* Reset remoto aceito.        */
static uint32_t         s_reset_accepted_ms;
static uint8_t          s_reset_rejected;    /* Último pedido foi negado.   */
static uint32_t         s_last_busoff_try_ms;
static CanStats_t       s_stats;

/* -------------------------------------------------------------------------- */
/*  Conversões de DLC                                                         */
/* -------------------------------------------------------------------------- */

/** Número de bytes (0..8) -> código de DLC da HAL. */
static uint32_t bytes_to_dlc(uint8_t len)
{
    switch (len) {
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

/** Código de DLC da HAL -> número de bytes (limitado a 8, CAN clássico). */
static uint8_t dlc_to_bytes(uint32_t dlc)
{
    switch (dlc) {
    case FDCAN_DLC_BYTES_0: return 0;
    case FDCAN_DLC_BYTES_1: return 1;
    case FDCAN_DLC_BYTES_2: return 2;
    case FDCAN_DLC_BYTES_3: return 3;
    case FDCAN_DLC_BYTES_4: return 4;
    case FDCAN_DLC_BYTES_5: return 5;
    case FDCAN_DLC_BYTES_6: return 6;
    case FDCAN_DLC_BYTES_7: return 7;
    default:                return 8;
    }
}

/* -------------------------------------------------------------------------- */
/*  Fila de TX                                                                */
/* -------------------------------------------------------------------------- */

/** Coloca um quadro na fila de TX. @return 1 se enfileirado, 0 se descartado. */
static uint8_t tx_enqueue(uint32_t id, const uint8_t *data, uint8_t len)
{
    uint8_t next = (uint8_t)((s_tx_head + 1U) & (CAN_TX_QUEUE_LEN - 1U));

    if (len > 8U) {
        len = 8U;
    }
    if (next == s_tx_tail) {
        s_stats.tx_dropped++;
        Debug_LogCanFrame(DBG_CAN_DROP, id, data, len);
        return 0;
    }

    CanFrame_t *f = &s_tx_queue[s_tx_head];
    f->id  = id;
    f->len = len;
    for (uint8_t i = 0; i < len; i++) {
        f->data[i] = data[i];
    }
    s_tx_head = next;
    s_stats.tx_queued++;
    return 1;
}

/** Monta o header de TX de um quadro CAN clássico com ID padrão. */
static FDCAN_TxHeaderTypeDef make_tx_header(uint32_t id, uint8_t len)
{
    FDCAN_TxHeaderTypeDef h = {
        .Identifier          = id,
        .IdType              = FDCAN_STANDARD_ID,
        .TxFrameType         = FDCAN_DATA_FRAME,
        .DataLength          = bytes_to_dlc(len),
        .ErrorStateIndicator = FDCAN_ESI_ACTIVE,
        .BitRateSwitch       = FDCAN_BRS_OFF,
        .FDFormat            = FDCAN_CLASSIC_CAN,
        .TxEventFifoControl  = FDCAN_NO_TX_EVENTS,
        .MessageMarker       = 0,
    };
    return h;
}

/** Move quadros da fila em software para o FIFO de hardware enquanto houver espaço. */
static void tx_flush(void)
{
    while (s_tx_tail != s_tx_head &&
           HAL_FDCAN_GetTxFifoFreeLevel(CAN_HANDLE) > 0U) {
        CanFrame_t *f = &s_tx_queue[s_tx_tail];
        FDCAN_TxHeaderTypeDef h = make_tx_header(f->id, f->len);

        if (HAL_FDCAN_AddMessageToTxFifoQ(CAN_HANDLE, &h, f->data) != HAL_OK) {
            break;  /* Tenta de novo na próxima chamada. */
        }
        Debug_LogCanFrame(DBG_CAN_TX, f->id, f->data, f->len);
        s_stats.tx_sent++;
        s_tx_tail = (uint8_t)((s_tx_tail + 1U) & (CAN_TX_QUEUE_LEN - 1U));
    }
}

/* -------------------------------------------------------------------------- */
/*  Recepção                                                                  */
/* -------------------------------------------------------------------------- */

/** Interpreta um quadro recebido (contexto do laço principal). */
static void rx_handle(const CanFrame_t *f, uint32_t now_ms)
{
    Debug_LogCanFrame(DBG_CAN_RX, f->id, f->data, f->len);

    switch (f->id) {
    case CAN_ID_SHUTDOWN_CMD:
        if (f->len >= 1U && f->data[0] == CAN_SHUTDOWN_KEY) {
            if (!s_shutdown_received) {
                DBG_LOG("CAN: comando de SHUTDOWN recebido");
            }
            s_shutdown_received = 1;
            SM_RequestFault(ERROR_CAN_SHUTDOWN);
        }
        break;

    case CAN_ID_RESET_CMD:
        if (f->len >= 1U && f->data[0] == CAN_RESET_KEY && !s_reset_pending) {
            if (SM_IsRemoteResetAllowed()) {
                DBG_LOG("CAN: comando de RESET aceito (estado %s)",
                        SM_StateName(SM_GetState()));
                s_reset_pending     = 1;
                s_reset_accepted_ms = now_ms;
            } else {
                DBG_LOG("CAN: comando de RESET REJEITADO em %s",
                        SM_StateName(SM_GetState()));
                s_reset_rejected = 1;
                s_stats.reset_rejected++;
            }
        }
        break;

    /* Novos comandos: adicionar um case aqui e liberar o ID no filtro em
     * CAN_Init() (hoje o filtro 0 aceita exatamente 0x010 e 0x011). */

    default:
        break;
    }
}

/** Esvazia a fila de RX. */
static void rx_process(uint32_t now_ms)
{
    while (s_rx_tail != s_rx_head) {
        rx_handle(&s_rx_queue[s_rx_tail], now_ms);
        s_rx_tail = (uint8_t)((s_rx_tail + 1U) & (CAN_RX_QUEUE_LEN - 1U));
    }
}

/**
 * @brief Callback da HAL: novo quadro no RX FIFO0 (contexto de interrupção).
 *        Apenas copia para a fila em software.
 */
void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t RxFifo0ITs)
{
    if ((RxFifo0ITs & FDCAN_IT_RX_FIFO0_NEW_MESSAGE) == 0U) {
        return;
    }

    while (HAL_FDCAN_GetRxFifoFillLevel(hfdcan, FDCAN_RX_FIFO0) > 0U) {
        FDCAN_RxHeaderTypeDef h;
        uint8_t data[64];   /* Tamanho máximo de FD, por segurança. */

        if (HAL_FDCAN_GetRxMessage(hfdcan, FDCAN_RX_FIFO0, &h, data) != HAL_OK) {
            break;
        }
        s_stats.rx_received++;

        uint8_t next = (uint8_t)((s_rx_head + 1U) & (CAN_RX_QUEUE_LEN - 1U));
        if (next == s_rx_tail) {
            s_stats.rx_dropped++;
            continue;
        }

        CanFrame_t *f = &s_rx_queue[s_rx_head];
        f->id  = h.Identifier;
        f->len = dlc_to_bytes(h.DataLength);
        for (uint8_t i = 0; i < f->len; i++) {
            f->data[i] = data[i];
        }
        s_rx_head = next;
    }
}

/* -------------------------------------------------------------------------- */
/*  Bus-off                                                                   */
/* -------------------------------------------------------------------------- */

/**
 * Em bus-off o FDCAN seta CCCR.INIT e para de transmitir. A recuperação é
 * limpar INIT; o controlador então aguarda 129 x 11 bits recessivos e volta.
 * Tentativas limitadas a uma a cada 100 ms.
 */
static void busoff_recover(uint32_t now_ms)
{
    FDCAN_ProtocolStatusTypeDef ps;

    if (HAL_FDCAN_GetProtocolStatus(CAN_HANDLE, &ps) != HAL_OK || !ps.BusOff) {
        return;
    }
    if ((uint32_t)(now_ms - s_last_busoff_try_ms) < 100U) {
        return;
    }
    s_last_busoff_try_ms = now_ms;
    s_stats.bus_off_count++;
    DBG_LOG("CAN: bus-off detectado, tentando recuperar (%lu)",
            (unsigned long)s_stats.bus_off_count);
    CLEAR_BIT(CAN_HANDLE->Instance->CCCR, FDCAN_CCCR_INIT);
}

/* -------------------------------------------------------------------------- */
/*  Montagem das mensagens                                                    */
/* -------------------------------------------------------------------------- */

static void put_u16_le(uint8_t *dst, uint16_t v)
{
    dst[0] = (uint8_t)(v & 0xFFU);
    dst[1] = (uint8_t)(v >> 8);
}

uint8_t CAN_SendError(void)
{
    uint8_t d[CAN_LEN_PDP_ERROR];
    uint16_t mask = SM_GetErrorMask();

    put_u16_le(&d[0], mask);
    d[2] = (uint8_t)SM_GetFirstError();
    d[3] = mask ? (uint8_t)SM_GetFaultState() : 0xFFU;
    return tx_enqueue(CAN_ID_PDP_ERROR, d, sizeof(d));
}

uint8_t CAN_SendState(uint32_t now_ms)
{
    uint8_t d[CAN_LEN_PDP_STATE];
    uint32_t t100 = SM_GetTimeInState(now_ms) / 100U;

    d[0] = (uint8_t)SM_GetState();
    d[1] = (uint8_t)SM_GetPreviousState();
    put_u16_le(&d[2], (t100 > 0xFFFFU) ? 0xFFFFU : (uint16_t)t100);
    d[4] = (uint8_t)((SM_IsWaitingBmsImd()     ? 0x01U : 0U) |
                     (SM_IsFaultOutputActive() ? 0x02U : 0U) |
                     (s_reset_rejected         ? 0x04U : 0U));
    return tx_enqueue(CAN_ID_PDP_STATE, d, sizeof(d));
}

uint8_t CAN_SendInputs(void)
{
    const Inputs_t *in = Inputs_Get();
    uint8_t d[CAN_LEN_PDP_INPUTS] = {0};
    uint8_t uc_fault_pin =
        (HAL_GPIO_ReadPin(UC_FAULT_GPIO_Port, UC_FAULT_Pin) == GPIO_PIN_SET) ? 1U : 0U;

    /* Byte 0: pinos pedidos na especificação (AUX no nível elétrico: 0 = fechada). */
    d[0] |= (uint8_t)(in->imd_fault         << 0);
    d[0] |= (uint8_t)(in->bms_fault         << 1);
    d[0] |= (uint8_t)((!in->air_minus_closed) << 2);
    d[0] |= (uint8_t)((!in->air_plus_closed)  << 3);
    d[0] |= (uint8_t)(in->hv_on             << 4);
    d[0] |= (uint8_t)(in->bus_charged       << 5);
    d[0] |= (uint8_t)(in->safety_ok         << 6);
    d[0] |= (uint8_t)(in->dc_connect        << 7);

    /* Byte 1: UC_FAULT e diagnósticos extras. */
    d[1] |= (uint8_t)(uc_fault_pin                       << 0);
    d[1] |= (uint8_t)(in->bus_high_limit                 << 1);
    d[1] |= (uint8_t)(in->bus_low_limit                  << 2);
    d[1] |= (uint8_t)((!SM_GetPlausAirMinus()->mismatch) << 3);
    d[1] |= (uint8_t)((!SM_GetPlausAirPlus()->mismatch)  << 4);
    d[1] |= (uint8_t)(s_shutdown_received                << 5);

    return tx_enqueue(CAN_ID_PDP_INPUTS, d, sizeof(d));
}

uint8_t CAN_SendAnalog(void)
{
    const Inputs_t *in = Inputs_Get();
    uint8_t d[CAN_LEN_PDP_ANALOG];

    put_u16_le(&d[0], in->dc_bus_ref);
    put_u16_le(&d[2], in->bat_sensing);
    return tx_enqueue(CAN_ID_PDP_ANALOG, d, sizeof(d));
}

void CAN_SendPeriodic(uint32_t now_ms)
{
    CAN_SendState(now_ms);
    CAN_SendInputs();
    CAN_SendAnalog();
    CAN_SendError();
}

/* -------------------------------------------------------------------------- */
/*  API pública                                                               */
/* -------------------------------------------------------------------------- */

void CAN_Init(void)
{
    FDCAN_FilterTypeDef f = {0};

    /* Filtro 0 (dual): aceita exatamente os IDs de shutdown e de reset no
     * RX FIFO0. Requer StdFiltersNbr >= 1 na configuração do FDCAN2 (.ioc). */
    f.IdType       = FDCAN_STANDARD_ID;
    f.FilterIndex  = 0;
    f.FilterType   = FDCAN_FILTER_DUAL;
    f.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
    f.FilterID1    = CAN_ID_SHUTDOWN_CMD;
    f.FilterID2    = CAN_ID_RESET_CMD;
    if (HAL_FDCAN_ConfigFilter(CAN_HANDLE, &f) != HAL_OK) {
        Error_Handler();
    }

    /* Rejeita tudo que não casar com algum filtro e todos os remote frames. */
    if (HAL_FDCAN_ConfigGlobalFilter(CAN_HANDLE, FDCAN_REJECT, FDCAN_REJECT,
                                     FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) != HAL_OK) {
        Error_Handler();
    }

    if (HAL_FDCAN_Start(CAN_HANDLE) != HAL_OK) {
        Error_Handler();
    }

    if (HAL_FDCAN_ActivateNotification(CAN_HANDLE, FDCAN_IT_RX_FIFO0_NEW_MESSAGE, 0) != HAL_OK) {
        Error_Handler();
    }
}

void CAN_Process(uint32_t now_ms)
{
    rx_process(now_ms);

    if (s_periodic_due) {
        s_periodic_due = 0;
        CAN_SendPeriodic(now_ms);
    }

    busoff_recover(now_ms);
    tx_flush();

    /* Reset remoto: espera as mensagens pendentes saírem (ou o tempo
     * limite) e reinicia. Após o reset o UC_FAULT volta a falha pelo
     * pull-down externo e a placa passa de novo pelo SETUP. */
    if (s_reset_pending) {
        uint8_t tx_empty = (s_tx_tail == s_tx_head) &&
                           (HAL_FDCAN_GetTxFifoFreeLevel(CAN_HANDLE) >= 3U);
        if (tx_empty || (uint32_t)(now_ms - s_reset_accepted_ms) >= CAN_RESET_FLUSH_MS) {
            NVIC_SystemReset();
        }
    }
}

void CAN_OnPeriodicTick(void)
{
    s_periodic_due = 1;
}

uint8_t CAN_IsShutdownReceived(void)
{
    return s_shutdown_received;
}

const CanStats_t *CAN_GetStats(void)
{
    return &s_stats;
}

/* -------------------------------------------------------------------------- */
/*  HAL error                                                                 */
/* -------------------------------------------------------------------------- */

void CAN_HalErrorLoop(uint32_t caller_pc, uint8_t state)
{
    /* Só dá para usar o CAN se ele chegou a ser iniciado. */
    uint8_t can_running = (CAN_HANDLE->State == HAL_FDCAN_STATE_BUSY) ? 1U : 0U;

    /* Interrupções desligadas: o SysTick parou, então a base de tempo é o
     * contador de ciclos do núcleo (DWT->CYCCNT). */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL        |= DWT_CTRL_CYCCNTENA_Msk;

    const uint32_t period = (SystemCoreClock / 1000U) * CAN_HAL_ERROR_PERIOD_MS;
    uint32_t last  = DWT->CYCCNT - period;   /* Primeiro envio imediato. */
    uint8_t  count = 0;

    for (;;) {
        if (!can_running) {
            continue;   /* Sem CAN: só resta o reset físico. */
        }

        if ((uint32_t)(DWT->CYCCNT - last) >= period) {
            last = DWT->CYCCNT;

            /* Recupera de bus-off, se for o caso. */
            FDCAN_ProtocolStatusTypeDef ps;
            if (HAL_FDCAN_GetProtocolStatus(CAN_HANDLE, &ps) == HAL_OK && ps.BusOff) {
                CLEAR_BIT(CAN_HANDLE->Instance->CCCR, FDCAN_CCCR_INIT);
            }

            uint8_t d[CAN_LEN_PDP_HAL_ERROR];
            d[0] = (uint8_t)(caller_pc);
            d[1] = (uint8_t)(caller_pc >> 8);
            d[2] = (uint8_t)(caller_pc >> 16);
            d[3] = (uint8_t)(caller_pc >> 24);
            d[4] = state;
            d[5] = count++;

            if (HAL_FDCAN_GetTxFifoFreeLevel(CAN_HANDLE) > 0U) {
                FDCAN_TxHeaderTypeDef h = make_tx_header(CAN_ID_PDP_HAL_ERROR, sizeof(d));
                (void)HAL_FDCAN_AddMessageToTxFifoQ(CAN_HANDLE, &h, d);
            }
        }

        /* Polling do RX FIFO0 (o filtro já só deixa passar shutdown e reset). */
        while (HAL_FDCAN_GetRxFifoFillLevel(CAN_HANDLE, FDCAN_RX_FIFO0) > 0U) {
            FDCAN_RxHeaderTypeDef h;
            uint8_t data[64];
            if (HAL_FDCAN_GetRxMessage(CAN_HANDLE, FDCAN_RX_FIFO0, &h, data) != HAL_OK) {
                break;
            }
            if (h.Identifier == CAN_ID_RESET_CMD &&
                dlc_to_bytes(h.DataLength) >= 1U && data[0] == CAN_RESET_KEY) {
                NVIC_SystemReset();
            }
        }
    }
}
