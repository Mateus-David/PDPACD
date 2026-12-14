/**
 ******************************************************************************
 * @file    Inputs.c
 * @brief   Aquisição e condicionamento das entradas da PDP (ver Inputs.h).
 *
 * Estratégia adotada:
 *   - Entradas digitais: leitura por varredura (polling) a 1 kHz com debounce
 *     por tempo de estabilidade. As EXTIs configuradas no .ioc são mantidas,
 *     mas servem apenas para contar bordas (diagnóstico). Motivo: no .ioc as
 *     EXTIs estão só em borda de SUBIDA, então a queda de SAFETY_OK, por
 *     exemplo, nunca geraria interrupção. A varredura cobre os dois sentidos e
 *     é determinística.
 *   - Entradas analógicas: o TIM6 (2 kHz, TRGO = update) dispara o ADC1, que
 *     converte IN1 (DC_BUS_REF) e IN2 (BAT_SENSING) em sequência e o DMA
 *     circular copia para adc_dma_buf[]. A cada sequência completa o callback
 *     atualiza uma média móvel de ADC_MA_N amostras por canal.
 ******************************************************************************
 */

#include <stddef.h>
#include "Inputs.h"
#include "main.h"
#include "app_config.h"

/* Handles gerados pelo CubeMX em main.c */
extern ADC_HandleTypeDef hadc1;
extern TIM_HandleTypeDef htim6;

/* -------------------------------------------------------------------------- */
/*  Tabela de entradas digitais                                               */
/* -------------------------------------------------------------------------- */

/** Descrição de uma entrada digital a ser amostrada. */
typedef struct {
    GPIO_TypeDef *port;
    uint16_t      pin;
    uint8_t       inverted;     /**< 1 = nível baixo significa "ativo".       */
    size_t        offset;       /**< Posição do campo dentro de Inputs_t.     */
} DigitalInputDef_t;

/** Estado do filtro de debounce de cada entrada. */
typedef struct {
    uint8_t  stable;            /**< Valor aceito (já filtrado).              */
    uint8_t  candidate;         /**< Último valor lido diferente do estável.  */
    uint32_t since_ms;          /**< Instante em que o candidato apareceu.    */
} Debounce_t;

#define DIN(port_, pin_, inv_, field_) \
    { (port_), (pin_), (inv_), offsetof(Inputs_t, field_) }

static const DigitalInputDef_t s_din[] = {
    DIN(SAFETY_OK_GPIO_Port,              SAFETY_OK_Pin,              0, safety_ok),
    DIN(BUS_CHARGED_GPIO_Port,            BUS_CHARGED_Pin,            0, bus_charged),
    DIN(HV_ON_GPIO_Port,                  HV_ON_Pin,                  0, hv_on),
    DIN(DC_CONNECT_GPIO_Port,             DC_CONNECT_Pin,             0, dc_connect),
    DIN(IMD_LED_GPIO_Port,                IMD_LED_Pin,                0, imd_fault),
    DIN(BMS_LED_GPIO_Port,                BMS_LED_Pin,                0, bms_fault),
    DIN(AIR_N_AUX_GPIO_Port,              AIR_N_AUX_Pin,              1, air_minus_closed),
    DIN(AIR_P_AUX_GPIO_Port,              AIR_P_AUX_Pin,              1, air_plus_closed),
    DIN(BUS_CHARGED_HIGH_LIMIT_GPIO_Port, BUS_CHARGED_HIGH_LIMIT_Pin, 0, bus_high_limit),
    DIN(BUS_CHARGED_LOW_LIMIT_GPIO_Port,  BUS_CHARGED_LOW_LIMIT_Pin,  0, bus_low_limit),
};

#define DIN_COUNT (sizeof(s_din) / sizeof(s_din[0]))

/* -------------------------------------------------------------------------- */
/*  Média móvel do ADC                                                        */
/* -------------------------------------------------------------------------- */

/** Média móvel de ADC_MA_N amostras com soma acumulada (O(1) por amostra). */
typedef struct {
    uint16_t buf[ADC_MA_N];
    uint32_t sum;
    uint8_t  idx;
} MovAvg_t;

enum { ADC_CH_DC_BUS_REF = 0, ADC_CH_BAT_SENSING = 1, ADC_CH_COUNT = 2 };

/* -------------------------------------------------------------------------- */
/*  Variáveis privadas                                                        */
/* -------------------------------------------------------------------------- */

static Inputs_t          s_inputs;
static Debounce_t        s_deb[DIN_COUNT];
static volatile uint16_t s_adc_dma_buf[ADC_CH_COUNT];   /* Destino do DMA.  */
static MovAvg_t          s_ma[ADC_CH_COUNT];
static volatile uint8_t  s_ma_ready = 0;
static volatile uint16_t s_adc_filtered[ADC_CH_COUNT];  /* Escrito na ISR.  */
static volatile uint32_t s_edge_count[16];              /* Por linha EXTI.  */

/* -------------------------------------------------------------------------- */
/*  Funções auxiliares                                                        */
/* -------------------------------------------------------------------------- */

/** Lê o nível lógico (já com a inversão aplicada) de uma entrada. */
static uint8_t din_read(const DigitalInputDef_t *d)
{
    uint8_t level = (HAL_GPIO_ReadPin(d->port, d->pin) == GPIO_PIN_SET) ? 1U : 0U;
    return d->inverted ? (uint8_t)!level : level;
}

/** Escreve um campo uint8_t de Inputs_t pela posição (offset). */
static void din_store(size_t offset, uint8_t value)
{
    *((uint8_t *)&s_inputs + offset) = value;
}

static void movavg_init(MovAvg_t *m, uint16_t first)
{
    for (uint32_t i = 0; i < ADC_MA_N; i++) {
        m->buf[i] = first;
    }
    m->sum = (uint32_t)first * ADC_MA_N;
    m->idx = 0;
}

/** Insere uma amostra e devolve a média arredondada. */
static uint16_t movavg_update(MovAvg_t *m, uint16_t x)
{
    m->sum -= m->buf[m->idx];
    m->sum += x;
    m->buf[m->idx] = x;
    m->idx = (uint8_t)((m->idx + 1U) & (ADC_MA_N - 1U));
    return (uint16_t)((m->sum + (ADC_MA_N / 2U)) >> ADC_MA_SHIFT);
}

/* -------------------------------------------------------------------------- */
/*  API pública                                                               */
/* -------------------------------------------------------------------------- */

void Inputs_Init(void)
{
    uint32_t now = HAL_GetTick();

    /* Começa o debounce com o nível atual dos pinos (sem transitórios). */
    for (uint32_t i = 0; i < DIN_COUNT; i++) {
        uint8_t v = din_read(&s_din[i]);
        s_deb[i].stable    = v;
        s_deb[i].candidate = v;
        s_deb[i].since_ms  = now;
        din_store(s_din[i].offset, v);
    }

    /* ADC: calibração -> DMA circular (2 canais) -> TIM6 como gatilho. */
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)s_adc_dma_buf, ADC_CH_COUNT) != HAL_OK) {
        Error_Handler();
    }
    if (HAL_TIM_Base_Start(&htim6) != HAL_OK) {
        Error_Handler();
    }
}

void Inputs_Update(uint32_t now_ms)
{
    for (uint32_t i = 0; i < DIN_COUNT; i++) {
        Debounce_t *d = &s_deb[i];
        uint8_t v = din_read(&s_din[i]);

        if (v == d->stable) {
            d->candidate = v;               /* Voltou ao estável: cancela. */
        } else if (v != d->candidate) {
            d->candidate = v;               /* Nova mudança: começa a contar. */
            d->since_ms  = now_ms;
        } else if ((uint32_t)(now_ms - d->since_ms) >= INPUT_DEBOUNCE_MS) {
            d->stable = v;                  /* Ficou estável tempo suficiente. */
            din_store(s_din[i].offset, v);
        }
    }

    /* Copia as médias do ADC (escritas na ISR) para o retrato. */
    __disable_irq();
    s_inputs.dc_bus_ref  = s_adc_filtered[ADC_CH_DC_BUS_REF];
    s_inputs.bat_sensing = s_adc_filtered[ADC_CH_BAT_SENSING];
    s_inputs.adc_ready   = s_ma_ready;
    __enable_irq();
}

const Inputs_t *Inputs_Get(void)
{
    return &s_inputs;
}

uint32_t Inputs_GetEdgeCount(uint16_t pin)
{
    for (uint32_t line = 0; line < 16U; line++) {
        if (pin == (uint16_t)(1U << line)) {
            return s_edge_count[line];
        }
    }
    return 0;
}

/* -------------------------------------------------------------------------- */
/*  Callbacks da HAL (contexto de interrupção)                                */
/* -------------------------------------------------------------------------- */

/**
 * @brief Fim de uma sequência de conversão (2 canais) - 2 kHz.
 *        Chamado pela ISR do DMA1_Channel1 (transferência completa).
 */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance != ADC1) {
        return;
    }

    if (!s_ma_ready) {
        for (uint32_t i = 0; i < ADC_CH_COUNT; i++) {
            movavg_init(&s_ma[i], s_adc_dma_buf[i]);
        }
        s_ma_ready = 1;
    }

    for (uint32_t i = 0; i < ADC_CH_COUNT; i++) {
        s_adc_filtered[i] = movavg_update(&s_ma[i], s_adc_dma_buf[i]);
    }
}

/**
 * @brief Callback das EXTIs (SAFETY_OK, BUS_CHARGED, IMD_LED, BMS_LED,
 *        BUS_CHARGED_HIGH_LIMIT). Apenas conta bordas para diagnóstico; a
 *        lógica usa os valores amostrados em Inputs_Update().
 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    for (uint32_t line = 0; line < 16U; line++) {
        if (GPIO_Pin == (uint16_t)(1U << line)) {
            s_edge_count[line]++;
            break;
        }
    }
}
