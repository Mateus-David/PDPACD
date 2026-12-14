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

/**
 * Falha de descarga: tempo máximo, contado a partir da entrada em SAFETY_OFF,
 * para HV_ON cair (inversor abaixo de 60 V). Se HV_ON continuar alto depois
 * disso -> ERROR_DISCHARGE_TIMEOUT. 5 s segue o limite usual do regulamento
 * (descarga abaixo de 60 V em até 5 s após a abertura das AIRs).
 * TODO: confirmar com o regulamento vigente e com o tempo real do circuito.
 */
#define DISCHARGE_TIMEOUT_MS        5000U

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

/*
 * Regras de plausibilidade (confirmadas com a equipe):
 *   AIR- fechada  <=>  SAFETY_OK
 *   AIR+ fechada  <=>  SAFETY_OK && BUS_CHARGED
 * A bobina da AIR+ é alimentada pelo shutdown circuit, então a AIR+ abre quando
 * o shutdown abre, mesmo com BUS_CHARGED ainda alto (barramento descarregando).
 */

/* ========================================================================== */
/*  Saída UC_FAULT                                                            */
/* ========================================================================== */

/**
 * Nível elétrico do pino UC_FAULT (PA7) que ABRE o shutdown circuit (falha).
 *
 * Confirmado com o hardware: UC_FAULT BAIXO = falha, ALTO = sem falha.
 * A placa tem um pull-down externo nesse pino, então durante o reset (pino em
 * alta impedância) e logo após energizar a saída já está em falha. O firmware
 * mantém a falha durante o SETUP e só leva o pino para ALTO depois que as
 * verificações iniciais passam. O rearme do circuito de falta (latch) é manual,
 * feito no hardware, sem ligação com o código.
 *
 * O pino é configurado como push-pull SEM pull interno: em open-drain o nível
 * alto dependeria do pull-up interno (~40 kOhm) brigando com o pull-down externo.
 */
#define UC_FAULT_FAULT_LEVEL        0

/* ========================================================================== */
/*  CAN                                                                       */
/* ========================================================================== */

/** Período das mensagens periódicas (gerado pelo TIM7 = 10 Hz). */
#define CAN_PERIODIC_MS             100U

/** Tamanho da fila de transmissão em software (quadros). Potência de 2. */
#define CAN_TX_QUEUE_LEN            16U

/** Tamanho da fila de recepção em software (quadros). Potência de 2. */
#define CAN_RX_QUEUE_LEN            8U

/**
 * Reset remoto: depois de aceitar o comando, espera a fila de TX esvaziar
 * (no máximo este tempo) antes de chamar NVIC_SystemReset().
 */
#define CAN_RESET_FLUSH_MS          20U

/** Período de repetição da mensagem de aviso de HAL error (Error_Handler). */
#define CAN_HAL_ERROR_PERIOD_MS     100U

/* ========================================================================== */
/*  LEDs de status (código de piscadas: ver Leds.h)                           */
/* ========================================================================== */

#define LED_HEARTBEAT_MS            500U   /**< LED1: alterna a cada 500 ms (1 Hz).        */
#define LED_SLOW_BLINK_MS           500U   /**< Piscada lenta (1 Hz): HV presente.         */
#define LED_FAST_BLINK_MS           125U   /**< Piscada rápida (4 Hz).                     */
#define LED_CODE_PULSE_MS           250U   /**< Código de erro: duração de cada aceso/apagado. */
#define LED_CODE_PAUSE_MS           1500U  /**< Código de erro: pausa entre repetições.    */

#endif /* INC_APP_CONFIG_H_ */
