/**
 ******************************************************************************
 * @file    State_Machine.c
 * @brief   Implementação da máquina de estados e da plausibilidade das AIRs.
 *
 * Regras gerais (valem em todos os estados, exceto ERROR):
 *   - Erro de plausibilidade em qualquer AIR          -> ERROR
 *   - Pedido de falha externo (shutdown via CAN)      -> ERROR
 *   - Erros têm prioridade sobre transições normais no mesmo passo.
 *   - ERROR é travado (latched): só sai com reset do microcontrolador, que
 *     reinicia em SETUP e, se tudo estiver ok, segue para SAFETY_OFF.
 *
 * Plausibilidade (seção 4 da especificação), com AUX já convertido para
 * "contatora fechada" em Inputs.c:
 *   - AIR- deve estar fechada  <=>  SAFETY_OK == 1
 *   - AIR+ deve estar fechada  <=>  SAFETY_OK && BUS_CHARGED  (a bobina da
 *     AIR+ é alimentada pelo shutdown circuit)
 *   Uma divergência só vira erro se persistir por PLAUS_DELAY_MS, o que cobre o
 *   tempo mecânico das contatoras após mudanças em SAFETY_OK/BUS_CHARGED.
 ******************************************************************************
 */

#include "State_Machine.h"
#include "app_config.h"

/* -------------------------------------------------------------------------- */
/*  Variáveis privadas                                                        */
/* -------------------------------------------------------------------------- */

static State_t      s_state;               /**< Estado atual.                         */
static State_t      s_prev_state;          /**< Estado anterior (para telemetria).    */
static uint32_t     s_state_entry_ms;      /**< Instante de entrada no estado atual.  */

static uint16_t     s_error_mask;          /**< Erros acumulados (bits ERROR_BIT).    */
static ErrorCode_t  s_first_error;         /**< Primeiro erro registrado.             */
static State_t      s_fault_state;         /**< Estado em que ocorreu a falha.        */
static volatile uint16_t s_pending_faults; /**< Pedidos externos (SM_RequestFault).   */

static uint8_t      s_precharge_check_done; /**< Verificação de 50% já realizada.     */
static uint8_t      s_waiting_bms_imd;      /**< Setup aguardando BMS/IMD limpar.     */

static AirPlaus_t   s_plaus_minus;
static AirPlaus_t   s_plaus_plus;

/* -------------------------------------------------------------------------- */
/*  Funções auxiliares                                                        */
/* -------------------------------------------------------------------------- */

/** Troca de estado, registrando o anterior e zerando o tempo no estado. */
static void enter_state(State_t next, uint32_t now_ms)
{
    s_prev_state     = s_state;
    s_state          = next;
    s_state_entry_ms = now_ms;

    if (next == STATE_PRECHARGE) {
        s_precharge_check_done = 0;
    }
    if (next != STATE_SETUP) {
        s_waiting_bms_imd = 0;
    }
}

/** Registra os erros e vai para ERROR. */
static void enter_fault(uint16_t errors, uint32_t now_ms)
{
    if (s_first_error == ERROR_NONE) {
        /* Causa raiz = menor código presente na máscara deste passo. */
        for (uint8_t code = 1; code < ERROR_COUNT; code++) {
            if (errors & ERROR_BIT(code)) {
                s_first_error = (ErrorCode_t)code;
                break;
            }
        }
        s_fault_state = s_state;
    }
    s_error_mask |= errors;
    enter_state(STATE_ERROR, now_ms);
}

/**
 * Atualiza a plausibilidade de uma contatora.
 * @return ERROR_BIT(code) se a divergência passou de PLAUS_DELAY_MS, senão 0.
 */
static uint16_t plaus_update(AirPlaus_t *p, uint8_t expected_closed,
                             uint8_t actual_closed, uint32_t now_ms,
                             ErrorCode_t code)
{
    p->expected_closed = expected_closed;

    if (actual_closed == expected_closed) {
        p->mismatch = 0;
        return 0;
    }

    if (!p->mismatch) {
        p->mismatch          = 1;
        p->mismatch_since_ms = now_ms;
        return 0;
    }

    if ((uint32_t)(now_ms - p->mismatch_since_ms) >= PLAUS_DELAY_MS) {
        return ERROR_BIT(code);
    }
    return 0;
}

/** Verifica as duas contatoras e devolve a máscara de erros de plausibilidade. */
static uint16_t check_plausibility(const Inputs_t *in, uint32_t now_ms)
{
    uint16_t errors = 0;

    uint8_t airp_expected = (in->safety_ok && in->bus_charged) ? 1U : 0U;

    errors |= plaus_update(&s_plaus_minus, in->safety_ok, in->air_minus_closed,
                           now_ms, ERROR_PLAUS_AIR_MINUS);
    errors |= plaus_update(&s_plaus_plus, airp_expected, in->air_plus_closed,
                           now_ms, ERROR_PLAUS_AIR_PLUS);
    return errors;
}

/* -------------------------------------------------------------------------- */
/*  Estados                                                                   */
/* -------------------------------------------------------------------------- */

/**
 * SETUP: espera SETUP_SETTLE_MS e executa as verificações iniciais, com o
 * UC_FAULT em falha (shutdown aberto).
 *  - Falha em BAT_SENSING, DC_CONNECT, ADC ou AIR fechada -> ERROR.
 *  - SAFETY_OK alto -> ERROR: a master switch está desligada no boot e o
 *    UC_FAULT mantém o shutdown aberto, então SAFETY_OK alto indica que o
 *    caminho do UC_FAULT não está abrindo o circuito.
 *  - BMS/IMD em falha NÃO levam a ERROR (nota da especificação): a placa
 *    permanece em SETUP aguardando o sinal limpar, já que o próprio
 *    shutdown circuit é aberto pelo BMS/IMD.
 *  - Tudo ok -> SAFETY_OFF.
 */
static State_t state_setup(const Inputs_t *in, uint32_t t_ms, uint16_t *errors)
{
    if (t_ms < SETUP_SETTLE_MS) {
        return STATE_SETUP;
    }

    if (!in->adc_ready) {
        *errors |= ERROR_BIT(ERROR_ADC_NOT_READY);
    }
    if (in->bat_sensing <= BAT_SENSING_THRESHOLD) {
        *errors |= ERROR_BIT(ERROR_BAT_SENSING_LOW);
    }
    if (!in->dc_connect) {
        *errors |= ERROR_BIT(ERROR_DC_CONNECT_OFF);
    }
    if (in->air_minus_closed || in->air_plus_closed) {
        *errors |= ERROR_BIT(ERROR_AIR_CLOSED_AT_SETUP);
    }
    if (in->safety_ok) {
        *errors |= ERROR_BIT(ERROR_SAFETY_OK_AT_SETUP);
    }

    if (*errors) {
        return STATE_SETUP;  /* enter_fault() é chamado por SM_Run. */
    }

    if (in->bms_fault || in->imd_fault) {
        s_waiting_bms_imd = 1;
        return STATE_SETUP;
    }

    s_waiting_bms_imd = 0;
    return STATE_SAFETY_OFF;
}

/**
 * SAFETY_OFF: aguarda o fechamento do shutdown circuit (SAFETY_OK).
 *  - SAFETY_OK alto                                  -> PRECHARGE
 *  - HV_ON ainda alto DISCHARGE_TIMEOUT_MS após a
 *    entrada no estado (inversor não descarregou)    -> ERROR (ERROR_DISCHARGE_TIMEOUT)
 */
static State_t state_safety_off(const Inputs_t *in, uint32_t t_ms, uint16_t *errors)
{
    if (in->safety_ok) {
        return STATE_PRECHARGE;
    }
    if (in->hv_on && t_ms >= DISCHARGE_TIMEOUT_MS) {
        *errors |= ERROR_BIT(ERROR_DISCHARGE_TIMEOUT);
    }
    return STATE_SAFETY_OFF;
}

/**
 * PRECHARGE: janela de PRECHARGE_TIMEOUT_MS contada desde a entrada no estado.
 *  - SAFETY_OK caiu                        -> SAFETY_OFF (pré-carga abortada)
 *  - BUS_CHARGED subiu                     -> RUNNING
 *  - Em 5 s: DC_BUS_REF < 50% BAT_SENSING  -> ERROR (ERROR_PRECHARGE_SLOW)
 *  - Em 10 s sem BUS_CHARGED               -> ERROR (ERROR_PRECHARGE_TIMEOUT)
 */
static State_t state_precharge(const Inputs_t *in, uint32_t t_ms, uint16_t *errors)
{
    if (!in->safety_ok) {
        return STATE_SAFETY_OFF;
    }
    if (in->bus_charged) {
        return STATE_RUNNING;
    }

    if (!s_precharge_check_done && t_ms >= PRECHARGE_CHECK_MS) {
        s_precharge_check_done = 1;
        if ((uint32_t)in->dc_bus_ref * 100U <
            (uint32_t)in->bat_sensing * PRECHARGE_MIN_PERCENT) {
            *errors |= ERROR_BIT(ERROR_PRECHARGE_SLOW);
        }
    }

    if (t_ms >= PRECHARGE_TIMEOUT_MS) {
        *errors |= ERROR_BIT(ERROR_PRECHARGE_TIMEOUT);
    }

    return STATE_PRECHARGE;
}

/**
 * RUNNING: volta para SAFETY_OFF se o shutdown abrir, se o barramento
 * descarregar ou se BMS/IMD sinalizarem falha.
 */
static State_t state_running(const Inputs_t *in)
{
    if (!in->safety_ok || !in->bus_charged || in->bms_fault || in->imd_fault) {
        return STATE_SAFETY_OFF;
    }
    return STATE_RUNNING;
}

/* -------------------------------------------------------------------------- */
/*  API pública                                                               */
/* -------------------------------------------------------------------------- */

void SM_Init(uint32_t now_ms)
{
    s_state                = STATE_SETUP;
    s_prev_state           = STATE_SETUP;
    s_state_entry_ms       = now_ms;
    s_error_mask           = 0;
    s_first_error          = ERROR_NONE;
    s_fault_state          = STATE_SETUP;
    s_pending_faults       = 0;
    s_precharge_check_done = 0;
    s_waiting_bms_imd      = 0;
    s_plaus_minus          = (AirPlaus_t){0};
    s_plaus_plus           = (AirPlaus_t){0};
}

State_t SM_Run(const Inputs_t *in, uint32_t now_ms)
{
    uint16_t errors = 0;
    uint32_t t_ms   = (uint32_t)(now_ms - s_state_entry_ms);
    State_t  next   = s_state;

    /* A plausibilidade é sempre atualizada (inclusive em ERROR) para que a
     * telemetria mostre o estado real das contatoras. */
    uint16_t plaus_errors = check_plausibility(in, now_ms);

    if (s_state == STATE_ERROR) {
        return s_state;  /* Travado até o reset. */
    }

    errors |= plaus_errors;

    /* Pedidos externos (ex.: shutdown via CAN). */
    if (s_pending_faults) {
        errors |= s_pending_faults;
        s_pending_faults = 0;
    }

    switch (s_state) {
    case STATE_SETUP:      next = state_setup(in, t_ms, &errors);     break;
    case STATE_SAFETY_OFF: next = state_safety_off(in, t_ms, &errors); break;
    case STATE_PRECHARGE:  next = state_precharge(in, t_ms, &errors); break;
    case STATE_RUNNING:    next = state_running(in);                  break;
    default:
        /* Estado inválido (corrupção de memória?): falha segura. */
        errors |= ERROR_BIT(ERROR_INTERNAL);
        break;
    }

    if (errors) {
        enter_fault(errors, now_ms);
    } else if (next != s_state) {
        enter_state(next, now_ms);
    }

    return s_state;
}

void SM_RequestFault(ErrorCode_t code)
{
    if (code > ERROR_NONE && code < ERROR_COUNT) {
        s_pending_faults |= ERROR_BIT(code);
    }
}

State_t SM_GetState(void)                 { return s_state; }
State_t SM_GetPreviousState(void)         { return s_prev_state; }
uint16_t SM_GetErrorMask(void)            { return s_error_mask; }
ErrorCode_t SM_GetFirstError(void)        { return s_first_error; }
State_t SM_GetFaultState(void)            { return s_fault_state; }
uint8_t SM_IsWaitingBmsImd(void)          { return s_waiting_bms_imd; }
const AirPlaus_t *SM_GetPlausAirMinus(void) { return &s_plaus_minus; }
const AirPlaus_t *SM_GetPlausAirPlus(void)  { return &s_plaus_plus; }

uint32_t SM_GetTimeInState(uint32_t now_ms)
{
    return (uint32_t)(now_ms - s_state_entry_ms);
}

uint8_t SM_IsFaultOutputActive(void)
{
    /* SETUP: shutdown aberto até as verificações iniciais passarem. */
    return (s_state == STATE_ERROR || s_state == STATE_SETUP) ? 1U : 0U;
}

uint8_t SM_IsRemoteResetAllowed(void)
{
    /* Nunca com alta tensão sendo aplicada ao inversor (PRECHARGE/RUNNING). */
    return (s_state == STATE_ERROR || s_state == STATE_SAFETY_OFF ||
            s_state == STATE_SETUP) ? 1U : 0U;
}

const char *SM_StateName(State_t state)
{
    static const char *const names[STATE_COUNT] = {
        [STATE_SETUP]      = "SETUP",
        [STATE_SAFETY_OFF] = "SAFETY_OFF",
        [STATE_PRECHARGE]  = "PRECHARGE",
        [STATE_RUNNING]    = "RUNNING",
        [STATE_ERROR]      = "ERROR",
    };
    return (state < STATE_COUNT) ? names[state] : "INVALID";
}

const char *SM_ErrorName(ErrorCode_t code)
{
    static const char *const names[ERROR_COUNT] = {
        [ERROR_NONE]                = "NONE",
        [ERROR_BAT_SENSING_LOW]     = "BAT_SENSING_LOW",
        [ERROR_DC_CONNECT_OFF]      = "DC_CONNECT_OFF",
        [ERROR_AIR_CLOSED_AT_SETUP] = "AIR_CLOSED_AT_SETUP",
        [ERROR_PLAUS_AIR_MINUS]     = "PLAUSIBILITY_AIR_MINUS",
        [ERROR_PLAUS_AIR_PLUS]      = "PLAUSIBILITY_AIR_PLUS",
        [ERROR_PRECHARGE_SLOW]      = "PRECHARGE_SLOW_50PCT_5S",
        [ERROR_PRECHARGE_TIMEOUT]   = "PRECHARGE_TIMEOUT_10S",
        [ERROR_CAN_SHUTDOWN]        = "CAN_SHUTDOWN",
        [ERROR_ADC_NOT_READY]       = "ADC_NOT_READY",
        [ERROR_INTERNAL]            = "INTERNAL",
        [ERROR_SAFETY_OK_AT_SETUP]  = "SAFETY_OK_AT_SETUP",
        [ERROR_DISCHARGE_TIMEOUT]   = "DISCHARGE_TIMEOUT",
    };
    return (code < ERROR_COUNT) ? names[code] : "UNKNOWN";
}
