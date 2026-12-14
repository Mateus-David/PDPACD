/**
 ******************************************************************************
 * @file    CAN.h
 * @brief   Comunicação CAN da PDP (FDCAN2, PB12 = RX, PB13 = TX, 500 kbit/s,
 *          quadros CAN clássicos com ID padrão de 11 bits).
 *
 * Arquitetura:
 *   - TX: as mensagens são montadas e colocadas numa fila em software
 *     (CAN_TX_QUEUE_LEN). CAN_Process() transfere da fila para o FIFO de
 *     hardware (3 posições) sempre que houver espaço. Assim nenhum quadro se
 *     perde quando várias mensagens são geradas no mesmo instante.
 *   - RX: a interrupção do RX FIFO0 só copia o quadro para uma fila em
 *     software; a interpretação acontece em CAN_Process(), no laço principal,
 *     fora do contexto de interrupção.
 *   - Periódicas: o TIM7 (10 Hz) chama CAN_OnPeriodicTick(), que apenas marca
 *     o envio; CAN_Process() monta e enfileira as mensagens.
 *
 * Payloads (todos little-endian / Intel). PROPOSTA - a validar com a equipe e
 * refletida em docs/PDP_2027.dbc:
 *
 *   0x320 SHUTDOWN_CMD (RX, DLC >= 1)
 *     [0]    = CAN_SHUTDOWN_KEY (0xA5) -> leva a PDP para ERROR
 *
 *   0x321 PDP_ERROR (TX, 10 Hz e na entrada em ERROR, DLC 4)
 *     [0..1] = máscara de erros (bit n = código n+1, ver ErrorCode_t)
 *     [2]    = primeiro erro (ErrorCode_t)
 *     [3]    = estado em que a falha ocorreu (State_t, 0xFF = sem falha)
 *
 *   0x322 PDP_STATE (TX, 10 Hz e a cada transição, DLC 5)
 *     [0]    = estado atual (State_t)
 *     [1]    = estado anterior (State_t)
 *     [2..3] = tempo no estado atual, em unidades de 100 ms (satura em 0xFFFF)
 *     [4]    = flags: b0 = Setup aguardando BMS/IMD, b1 = UC_FAULT ativo
 *
 *   0x323 PDP_INPUTS (TX, 10 Hz, DLC 2) - telemetria dos pinos
 *     [0] b0 IMD_LED      b1 BMS_LED      b2 AIR-AUX (nível do pino)
 *         b3 AIR+AUX (nível do pino)      b4 HV_ON    b5 BUS_CHARGED
 *         b6 SAFETY_OK    b7 DC_CONNECT
 *     [1] b0 UC_FAULT (nível do pino)     b1 BUS_CHARGED_HIGH_LIMIT
 *         b2 BUS_CHARGED_LOW_LIMIT        b3 AIR- plausível
 *         b4 AIR+ plausível               b5 shutdown CAN recebido
 *
 *   0x324 PDP_ANALOG (TX, 10 Hz, DLC 4)
 *     [0..1] = DC_BUS_REF  (contagens do ADC, filtrado)
 *     [2..3] = BAT_SENSING (contagens do ADC, filtrado)
 ******************************************************************************
 */

#ifndef INC_CAN_H_
#define INC_CAN_H_

#include <stdint.h>

/* --- Identificadores (11 bits) --- */
#define CAN_ID_SHUTDOWN_CMD   0x320U   /**< RX: comando de shutdown.          */
#define CAN_ID_PDP_ERROR      0x321U   /**< TX: detalhamento de erros.        */
#define CAN_ID_PDP_STATE      0x322U   /**< TX: estado da máquina.            */
#define CAN_ID_PDP_INPUTS     0x323U   /**< TX: telemetria dos pinos.         */
#define CAN_ID_PDP_ANALOG     0x324U   /**< TX: leituras analógicas.          */

/* --- Tamanhos (DLC) --- */
#define CAN_LEN_PDP_ERROR     4U
#define CAN_LEN_PDP_STATE     5U
#define CAN_LEN_PDP_INPUTS    2U
#define CAN_LEN_PDP_ANALOG    4U

/** Valor do byte 0 que valida o comando de shutdown (evita disparo por ruído). */
#define CAN_SHUTDOWN_KEY      0xA5U

/** Estatísticas para diagnóstico (ver no Live Expressions do debugger). */
typedef struct {
    uint32_t tx_queued;      /**< Quadros colocados na fila de TX.            */
    uint32_t tx_sent;        /**< Quadros entregues ao FIFO de hardware.      */
    uint32_t tx_dropped;     /**< Quadros descartados (fila cheia).           */
    uint32_t rx_received;    /**< Quadros recebidos pelo filtro.              */
    uint32_t rx_dropped;     /**< Quadros perdidos (fila de RX cheia).        */
    uint32_t bus_off_count;  /**< Quantas vezes o controlador entrou em bus-off. */
} CanStats_t;

/**
 * @brief Configura o filtro de RX, inicia o FDCAN2 e habilita a interrupção.
 * @note  Chamar depois de MX_FDCAN2_Init().
 */
void CAN_Init(void);

/**
 * @brief Tarefa do laço principal: trata quadros recebidos, envia as
 *        periódicas quando o TIM7 pediu, esvazia a fila de TX e recupera de
 *        bus-off. Chamar a cada iteração do laço.
 */
void CAN_Process(uint32_t now_ms);

/** @brief Chamado pelo callback do TIM7 (10 Hz). Só marca o envio. */
void CAN_OnPeriodicTick(void);

/* --- Montagem e enfileiramento de cada mensagem (retorno 1 = enfileirada) --- */
uint8_t CAN_SendError(void);
uint8_t CAN_SendState(uint32_t now_ms);
uint8_t CAN_SendInputs(void);
uint8_t CAN_SendAnalog(void);

/** @brief Enfileira todas as mensagens periódicas. */
void CAN_SendPeriodic(uint32_t now_ms);

/** @brief 1 se um comando de shutdown válido já foi recebido. */
uint8_t CAN_IsShutdownReceived(void);

/** @brief Estatísticas de TX/RX. */
const CanStats_t *CAN_GetStats(void);

#endif /* INC_CAN_H_ */
