/**
 ******************************************************************************
 * @file    Inputs.h
 * @brief   Aquisição e condicionamento das entradas da PDP.
 *
 * Responsável por:
 *   - amostrar as entradas digitais a cada APP_TICK_MS com filtro de debounce;
 *   - converter as entradas com lógica invertida (AIR-AUX, AIR+AUX) para um
 *     significado lógico ("contatora fechada");
 *   - filtrar as leituras analógicas (DC_BUS_REF e BAT_SENSING) com média
 *     móvel alimentada pelo DMA do ADC1 (disparado pelo TIM6 a 2 kHz).
 *
 * Este header NÃO depende da HAL, para que a máquina de estados possa ser
 * compilada e testada no PC (ver tests/).
 ******************************************************************************
 */

#ifndef INC_INPUTS_H_
#define INC_INPUTS_H_

#include <stdint.h>

/**
 * @brief Retrato filtrado de todas as entradas da placa.
 *
 * Todos os campos digitais valem 0 ou 1 e já estão com o significado lógico
 * indicado no comentário (a inversão elétrica é tratada em Inputs.c).
 */
typedef struct {
    /* --- Entradas digitais (após debounce) --- */
    uint8_t safety_ok;          /**< PB1  - 1 = shutdown circuit fechado.                 */
    uint8_t bus_charged;        /**< PA4  - 1 = DC bus >= 90% da tensão da bateria.        */
    uint8_t hv_on;              /**< PA3  - 1 = mais de 60 V no inversor.                  */
    uint8_t dc_connect;         /**< PC14 - 1 = conector do inversor conectado.            */
    uint8_t imd_fault;          /**< PA5  - 1 = IMD acusando falha (IMD_LED alto).         */
    uint8_t bms_fault;          /**< PA6  - 1 = BMS acusando falha (BMS_LED alto).         */
    uint8_t air_minus_closed;   /**< PB0  - 1 = AIR- fechada (AIR-AUX em nível BAIXO).     */
    uint8_t air_plus_closed;    /**< PB2  - 1 = AIR+ fechada (AIR+AUX em nível BAIXO).     */
    uint8_t bus_high_limit;     /**< PB10 - 1 = tensão do inversor acima do limite sup.   */
    uint8_t bus_low_limit;      /**< PC13 - 1 = tensão do inversor acima do limite inf.   */

    /* --- Entradas analógicas (contagens do ADC após média móvel) --- */
    uint16_t dc_bus_ref;        /**< PA0 / ADC1_IN1 - tensão escalonada do DC bus.        */
    uint16_t bat_sensing;       /**< PA1 / ADC1_IN2 - tensão escalonada da bateria HV.    */
    uint8_t  adc_ready;         /**< 1 após a média móvel receber as primeiras amostras.  */
} Inputs_t;

/**
 * @brief Inicializa o filtro das entradas e dispara a aquisição do ADC
 *        (calibração, DMA circular e TIM6 como gatilho).
 * @note  Chamar uma vez, depois das funções MX_xxx_Init().
 */
void Inputs_Init(void);

/**
 * @brief Amostra as entradas digitais e aplica o debounce.
 * @param now_ms Tempo atual (HAL_GetTick()).
 * @note  Chamar a cada APP_TICK_MS, a partir do laço principal.
 */
void Inputs_Update(uint32_t now_ms);

/** @brief Retorna o retrato filtrado mais recente das entradas. */
const Inputs_t *Inputs_Get(void);

/**
 * @brief Contadores de bordas detectadas pelas EXTIs (diagnóstico de ruído).
 * @param pin Máscara GPIO_PIN_x do pino.
 * @return Número de interrupções recebidas desde o boot.
 */
uint32_t Inputs_GetEdgeCount(uint16_t pin);

#endif /* INC_INPUTS_H_ */
