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
 *   - HAL error: CAN_HalErrorLoop() assume o controle depois do
 *     Error_Handler(), com interrupções desligadas, transmitindo o aviso
 *     PDP_HAL_ERROR e aguardando o comando de reset por polling.
 *
 * IDs a partir de CAN_ID_BASE (0x010). Quanto menor o ID, maior a prioridade
 * no barramento: comandos primeiro, depois avisos, depois telemetria.
 * Todos os campos multi-byte são little-endian (Intel). Ver docs/PDP_2027.dbc.
 *
 *   0x010 PDP_SHUTDOWN_CMD (RX, DLC >= 1)
 *     [0]    = CAN_SHUTDOWN_KEY (0xA5) -> PDP vai para ERROR (abre o shutdown)
 *
 *   0x011 PDP_RESET_CMD (RX, DLC >= 1)
 *     [0]    = CAN_RESET_KEY (0x5A) -> reinicia o microcontrolador.
 *              Aceito em SETUP, SAFETY_OFF, ERROR e no HAL error. Ignorado em
 *              PRECHARGE e RUNNING (flag "reset rejeitado" em PDP_STATE).
 *
 *   0x012 PDP_HAL_ERROR (TX, a cada 100 ms enquanto preso no Error_Handler, DLC 6)
 *     [0..3] = endereço de quem chamou Error_Handler() (procure no .map/.list)
 *     [4]    = estado da máquina no momento da falha (State_t)
 *     [5]    = contador de envio (incrementa a cada repetição)
 *
 *   0x013 PDP_ERROR (TX, 10 Hz e na entrada em ERROR, DLC 4)
 *     [0..1] = máscara de erros (bit n = código n+1, ver ErrorCode_t)
 *     [2]    = primeiro erro (ErrorCode_t)
 *     [3]    = estado em que a falha ocorreu (State_t, 0xFF = sem falha)
 *
 *   0x014 PDP_STATE (TX, 10 Hz, na inicialização e a cada transição, DLC 5)
 *     [0]    = estado atual (State_t)
 *     [1]    = estado anterior (State_t)
 *     [2..3] = tempo no estado atual, em unidades de 100 ms (satura em 0xFFFF)
 *     [4]    = flags: b0 Setup aguardando BMS/IMD, b1 UC_FAULT em falha,
 *                     b2 pedido de reset remoto rejeitado
 *
 *   0x015 PDP_INPUTS (TX, 10 Hz, DLC 2) - telemetria dos pinos
 *     [0] b0 IMD_LED      b1 BMS_LED      b2 AIR-AUX (nível do pino)
 *         b3 AIR+AUX (nível do pino)      b4 HV_ON    b5 BUS_CHARGED
 *         b6 SAFETY_OK    b7 DC_CONNECT
 *     [1] b0 UC_FAULT (nível do pino: 0 = falha)  b1 BUS_CHARGED_HIGH_LIMIT
 *         b2 BUS_CHARGED_LOW_LIMIT    b3 AIR- plausível
 *         b4 AIR+ plausível           b5 shutdown CAN recebido
 *
 *   0x016 PDP_ANALOG (TX, 10 Hz, DLC 4)
 *     [0..1] = DC_BUS_REF  (contagens do ADC, filtrado)
 *     [2..3] = BAT_SENSING (contagens do ADC, filtrado)
 ******************************************************************************
 */

#ifndef INC_CAN_H_
#define INC_CAN_H_

#include <stdint.h>

/* --- Identificadores (11 bits) --- */
#define CAN_ID_BASE           0x010U
#define CAN_ID_SHUTDOWN_CMD   (CAN_ID_BASE + 0U)  /**< 0x010 RX: comando de shutdown.   */
#define CAN_ID_RESET_CMD      (CAN_ID_BASE + 1U)  /**< 0x011 RX: comando de reset.      */
#define CAN_ID_PDP_HAL_ERROR  (CAN_ID_BASE + 2U)  /**< 0x012 TX: aviso de HAL error.    */
#define CAN_ID_PDP_ERROR      (CAN_ID_BASE + 3U)  /**< 0x013 TX: detalhamento de erros. */
#define CAN_ID_PDP_STATE      (CAN_ID_BASE + 4U)  /**< 0x014 TX: estado da máquina.     */
#define CAN_ID_PDP_INPUTS     (CAN_ID_BASE + 5U)  /**< 0x015 TX: telemetria dos pinos.  */
#define CAN_ID_PDP_ANALOG     (CAN_ID_BASE + 6U)  /**< 0x016 TX: leituras analógicas.   */

/* --- Tamanhos (DLC) --- */
#define CAN_LEN_PDP_HAL_ERROR 6U
#define CAN_LEN_PDP_ERROR     4U
#define CAN_LEN_PDP_STATE     5U
#define CAN_LEN_PDP_INPUTS    2U
#define CAN_LEN_PDP_ANALOG    4U

/** Byte 0 que valida o comando de shutdown (evita disparo por ruído). */
#define CAN_SHUTDOWN_KEY      0xA5U

/** Byte 0 que valida o comando de reset. */
#define CAN_RESET_KEY         0x5AU

/** Estatísticas para diagnóstico (ver no Live Expressions do debugger). */
typedef struct {
    uint32_t tx_queued;      /**< Quadros colocados na fila de TX.            */
    uint32_t tx_sent;        /**< Quadros entregues ao FIFO de hardware.      */
    uint32_t tx_dropped;     /**< Quadros descartados (fila cheia).           */
    uint32_t rx_received;    /**< Quadros recebidos pelo filtro.              */
    uint32_t rx_dropped;     /**< Quadros perdidos (fila de RX cheia).        */
    uint32_t bus_off_count;  /**< Quantas vezes o controlador entrou em bus-off. */
    uint32_t reset_rejected; /**< Pedidos de reset ignorados (PRECHARGE/RUNNING). */
} CanStats_t;

/**
 * @brief Configura o filtro de RX, inicia o FDCAN2 e habilita a interrupção.
 * @note  Chamar depois de MX_FDCAN2_Init().
 */
void CAN_Init(void);

/**
 * @brief Tarefa do laço principal: trata quadros recebidos, envia as
 *        periódicas quando o TIM7 pediu, esvazia a fila de TX, recupera de
 *        bus-off e executa o reset remoto pendente. Chamar a cada iteração.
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

/**
 * @brief Laço do HAL error (nunca retorna). Chamado com interrupções
 *        desligadas. Se o FDCAN já estiver rodando, transmite PDP_HAL_ERROR a
 *        cada CAN_HAL_ERROR_PERIOD_MS e reinicia a placa ao receber
 *        PDP_RESET_CMD. Se o FDCAN não chegou a iniciar, apenas trava.
 * @param caller_pc Endereço de quem chamou Error_Handler().
 * @param state     Estado da máquina no momento da falha.
 */
void CAN_HalErrorLoop(uint32_t caller_pc, uint8_t state) __attribute__((noreturn));

#endif /* INC_CAN_H_ */
