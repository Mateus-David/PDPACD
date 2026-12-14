/**
 ******************************************************************************
 * @file    app_config.h
 * @brief   Parâmetros ajustáveis do firmware da PDP 2027.
 *
 * Todos os tempos, limiares e polaridades que podem mudar durante os testes
 * de bancada ficam centralizados aqui. Nenhum outro arquivo deve ter "números
 * mágicos" relacionados à lógica de segurança.
 *
 * Unidades:
 *   - tempos em milissegundos (ms), contados pelo SysTick (HAL_GetTick);
 *   - tensões em contagens brutas do ADC (resolução definida em ADC_BITS).
 ******************************************************************************
 */

#ifndef INC_APP_CONFIG_H_
#define INC_APP_CONFIG_H_

/* ========================================================================== */
/*  Depuração                                                                 */
/* ========================================================================== */

/**
 * DEBUG_MODE = 1 habilita as mensagens de log (printf via ITM/SWO).
 * Por padrão acompanha a configuração de build: ligado em Debug (o CubeIDE e o
 * CMake definem DEBUG), desligado em Release. Pode ser forçado com -DDEBUG_MODE=0/1.
 *
 * IMPORTANTE: o modo debug só ADICIONA logs. Ele nunca altera a lógica de
 * segurança nem impede o envio das mensagens CAN.
 */
#ifndef DEBUG_MODE
#  ifdef DEBUG
#    define DEBUG_MODE 1
#  else
#    define DEBUG_MODE 0
#  endif
#endif

/** Período do dump completo das entradas no log (0 = desabilitado). */
#define DEBUG_DUMP_PERIOD_MS        1000U

/** 1 = loga cada quadro CAN transmitido/recebido (gera muito texto). */
#define DEBUG_CAN_VERBOSE           0

/**
 * Saída do printf:
 *   0 = ITM/SWO (padrão; não precisa de periférico, ver no SWV ITM Data Console
 *       do STM32CubeIDE, porta 0);
 *   1 = LPUART1 (exige habilitar o LPUART1 no .ioc e HAL_UART_MODULE_ENABLED).
 */
#define DEBUG_OUTPUT_UART           0

/* ========================================================================== */
/*  Laço principal                                                            */
/* ========================================================================== */

/** Período de execução da máquina de estados e da leitura das entradas. */
#define APP_TICK_MS                 1U

/* ========================================================================== */
/*  Entradas digitais                                                         */
/* ========================================================================== */

/**
 * Tempo que uma entrada digital precisa ficar estável para que a mudança seja
 * aceita (filtro anti-ruído / debounce). Amostragem a cada APP_TICK_MS.
 */
#define INPUT_DEBOUNCE_MS           5U

/* ========================================================================== */
/*  Entradas analógicas                                                       */
/* ========================================================================== */

/** Resolução configurada no ADC1 (o .ioc está em 8 bits). */
#define ADC_BITS                    8U
#define ADC_MAX_COUNTS              ((1U << ADC_BITS) - 1U)

/** Média móvel: N = 2^ADC_MA_SHIFT amostras (a 2 kHz, 8 amostras = 4 ms). */
#define ADC_MA_SHIFT                3U
#define ADC_MA_N                    (1U << ADC_MA_SHIFT)

/**
 * Valor mínimo de BAT_SENSING (contagens) para considerar a bateria presente.
 * A especificação pede "> 0"; o valor abaixo foi herdado do código original.
 * TODO: calibrar com o divisor resistivo real da placa.
 */
#define BAT_SENSING_THRESHOLD       200U

/* ========================================================================== */
/*  Máquina de estados                                                        */
/* ========================================================================== */

/**
 * Tempo de espera no estado Setup antes de avaliar as verificações iniciais.
 * Garante que o debounce e a média móvel do ADC já estejam preenchidos.
 */
#define SETUP_SETTLE_MS             100U

/** Pré-carga: instante da verificação de 50% (DC_BUS_REF >= 50% BAT_SENSING). */
#define PRECHARGE_CHECK_MS          5000U

/** Pré-carga: tempo máximo para BUS_CHARGED subir. */
#define PRECHARGE_TIMEOUT_MS        10000U

/** Percentual mínimo de DC_BUS_REF/BAT_SENSING na verificação de PRECHARGE_CHECK_MS. */
#define PRECHARGE_MIN_PERCENT       50U

/* ========================================================================== */
/*  Plausibilidade das contatoras (AIRs)                                      */
/* ========================================================================== */

/**
 * Tempo máximo que o estado de uma contatora pode divergir do esperado antes de
 * acusar erro de plausibilidade. Cobre o tempo mecânico de abertura/fechamento
 * do relé após mudanças em SAFETY_OK ou BUS_CHARGED.
 * TODO: medir o tempo real das contatoras e ajustar (datasheet + margem).
 */
#define PLAUS_DELAY_MS              100U

/**
 * Regra esperada para a AIR+:
 *   1 = AIR+ fechada  <=>  SAFETY_OK && BUS_CHARGED   (padrão)
 *   0 = AIR+ fechada  <=>  BUS_CHARGED                (texto literal da especificação)
 *
 * O padrão considera que a bobina da AIR+ é alimentada pelo shutdown circuit:
 * quando o shutdown abre com o barramento ainda carregado, BUS_CHARGED continua
 * alto por alguns instantes, mas a AIR+ abre. A regra literal acusaria um falso
 * erro de plausibilidade nesse caso. (Mesma lógica do código original no TIM3.)
 */
#define PLAUS_AIRP_REQUIRES_SAFETY  1

/* ========================================================================== */
/*  Saída UC_FAULT                                                            */
/* ========================================================================== */

/**
 * Nível elétrico do pino UC_FAULT (PA7, open-drain com pull-up) que ABRE o
 * shutdown circuit (falha).
 *
 * ATENÇÃO - ponto a confirmar com o hardware: a especificação é contraditória.
 *   - Tabela de pinout: "Alto = Falha"            -> UC_FAULT_FAULT_LEVEL = 1
 *   - Máquina de estados: "Erro: UC_FAULT = 0"    -> UC_FAULT_FAULT_LEVEL = 0
 * O padrão segue a tabela de pinout e o código original (SET em falha), que
 * também é o caso fail-safe: com o MCU em reset o pino fica em alta impedância
 * e o pull-up leva a linha para nível alto (falha).
 */
#define UC_FAULT_FAULT_LEVEL        1

/* ========================================================================== */
/*  CAN                                                                       */
/* ========================================================================== */

/** Período das mensagens periódicas (gerado pelo TIM7 = 10 Hz). */
#define CAN_PERIODIC_MS             100U

/** Tamanho da fila de transmissão em software (quadros). Potência de 2. */
#define CAN_TX_QUEUE_LEN            16U

/** Tamanho da fila de recepção em software (quadros). Potência de 2. */
#define CAN_RX_QUEUE_LEN            8U

/* ========================================================================== */
/*  LEDs de status (provisório - código de piscadas ainda a definir)          */
/* ========================================================================== */

#define LED_HEARTBEAT_MS            500U   /**< LED1 alterna a cada 500 ms (1 Hz). */
#define LED_FAST_BLINK_MS           125U   /**< Piscada rápida (4 Hz).            */

#endif /* INC_APP_CONFIG_H_ */
