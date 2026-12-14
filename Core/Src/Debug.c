/**
 ******************************************************************************
 * @file    Debug.c
 * @brief   Implementação das funções de depuração (ver Debug.h).
 ******************************************************************************
 */

#include "Debug.h"
#include "main.h"

#if DEBUG_MODE

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

#if DEBUG_OUTPUT_UART
extern UART_HandleTypeDef hlpuart1;
#endif

/* -------------------------------------------------------------------------- */
/*  Retarget do printf                                                        */
/* -------------------------------------------------------------------------- */

/**
 * @brief Chamado pelo _write() de syscalls.c para cada caractere do printf.
 *        ITM_SendChar() retorna imediatamente se o debugger não habilitou o
 *        ITM, então é seguro deixar ligado mesmo sem o probe conectado.
 */
int __io_putchar(int ch)
{
#if DEBUG_OUTPUT_UART
    HAL_UART_Transmit(&hlpuart1, (uint8_t *)&ch, 1, 10);
#else
    ITM_SendChar((uint32_t)ch);
#endif
    return ch;
}

void Debug_Log(const char *fmt, ...)
{
    va_list args;
    printf("[%8lu] ", (unsigned long)HAL_GetTick());
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("\r\n");
}

/* -------------------------------------------------------------------------- */
/*  Tabela de entradas digitais para log de mudanças                          */
/* -------------------------------------------------------------------------- */

typedef struct {
    const char *name;
    size_t      offset;
} DbgField_t;

#define DBG_FIELD(f) { #f, offsetof(Inputs_t, f) }

static const DbgField_t s_fields[] = {
    DBG_FIELD(safety_ok),
    DBG_FIELD(bus_charged),
    DBG_FIELD(hv_on),
    DBG_FIELD(dc_connect),
    DBG_FIELD(imd_fault),
    DBG_FIELD(bms_fault),
    DBG_FIELD(air_minus_closed),
    DBG_FIELD(air_plus_closed),
    DBG_FIELD(bus_high_limit),
    DBG_FIELD(bus_low_limit),
};

#define DBG_FIELD_COUNT (sizeof(s_fields) / sizeof(s_fields[0]))

static uint8_t field_value(const Inputs_t *in, size_t offset)
{
    return *((const uint8_t *)in + offset);
}

/* -------------------------------------------------------------------------- */
/*  API pública                                                               */
/* -------------------------------------------------------------------------- */

void Debug_Init(void)
{
    printf("\r\n========================================\r\n");
    printf(" PDP 2027 - firmware (STM32G473)\r\n");
    printf(" build: %s %s\r\n", __DATE__, __TIME__);
    printf("========================================\r\n");

    /* Causa do último reset (útil para detectar watchdog/brown-out). */
    printf("reset: ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_BORRST))  printf("BOR ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_PINRST))  printf("PIN ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_SFTRST))  printf("SOFTWARE ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST)) printf("IWDG ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_WWDGRST)) printf("WWDG ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_LPWRRST)) printf("LOW_POWER ");
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_OBLRST))  printf("OPTION_BYTE ");
    printf("\r\n");
    __HAL_RCC_CLEAR_RESET_FLAGS();

    printf("config: UC_FAULT nivel de falha=%d, plaus=%ums, debounce=%ums\r\n",
           UC_FAULT_FAULT_LEVEL, (unsigned)PLAUS_DELAY_MS, (unsigned)INPUT_DEBOUNCE_MS);
}

void Debug_LogTransition(State_t from, State_t to)
{
    DBG_LOG("STATE %s -> %s", SM_StateName(from), SM_StateName(to));

    if (to == STATE_ERROR) {
        DBG_LOG("  falha em %s, primeiro erro: %s",
                SM_StateName(SM_GetFaultState()),
                SM_ErrorName(SM_GetFirstError()));
        Debug_LogErrors(SM_GetErrorMask());
    }
}

void Debug_LogErrors(uint16_t error_mask)
{
    if (error_mask == 0) {
        DBG_LOG("  erros: nenhum");
        return;
    }
    for (uint8_t code = 1; code < ERROR_COUNT; code++) {
        if (error_mask & ERROR_BIT(code)) {
            DBG_LOG("  erro %2u: %s", code, SM_ErrorName((ErrorCode_t)code));
        }
    }
}

void Debug_DumpInputs(const Inputs_t *in)
{
    const AirPlaus_t *pm = SM_GetPlausAirMinus();
    const AirPlaus_t *pp = SM_GetPlausAirPlus();

    DBG_LOG("---- %s (%lu ms) erros=0x%04X ----",
            SM_StateName(SM_GetState()),
            (unsigned long)SM_GetTimeInState(HAL_GetTick()),
            SM_GetErrorMask());
    printf("  SAFETY_OK=%u BUS_CHARGED=%u HV_ON=%u DC_CONNECT=%u\r\n",
           in->safety_ok, in->bus_charged, in->hv_on, in->dc_connect);
    printf("  IMD=%u BMS=%u HIGH_LIM=%u LOW_LIM=%u\r\n",
           in->imd_fault, in->bms_fault, in->bus_high_limit, in->bus_low_limit);
    printf("  AIR-: fechada=%u esperado=%u %s | AIR+: fechada=%u esperado=%u %s\r\n",
           in->air_minus_closed, pm->expected_closed, pm->mismatch ? "DIVERGE" : "ok",
           in->air_plus_closed,  pp->expected_closed, pp->mismatch ? "DIVERGE" : "ok");
    printf("  ADC: DC_BUS_REF=%u BAT_SENSING=%u (ready=%u)\r\n",
           in->dc_bus_ref, in->bat_sensing, in->adc_ready);
    printf("  EXTI: SAFETY_OK=%lu BUS_CHARGED=%lu IMD=%lu BMS=%lu\r\n",
           (unsigned long)Inputs_GetEdgeCount(SAFETY_OK_Pin),
           (unsigned long)Inputs_GetEdgeCount(BUS_CHARGED_Pin),
           (unsigned long)Inputs_GetEdgeCount(IMD_LED_Pin),
           (unsigned long)Inputs_GetEdgeCount(BMS_LED_Pin));
}

void Debug_Periodic(const Inputs_t *in, uint32_t now_ms)
{
    static Inputs_t s_last;
    static uint8_t  s_has_last = 0;
    static uint32_t s_last_dump_ms = 0;

    /* Loga qualquer mudança em entrada digital (já filtrada). */
    if (s_has_last) {
        for (uint32_t i = 0; i < DBG_FIELD_COUNT; i++) {
            uint8_t a = field_value(&s_last, s_fields[i].offset);
            uint8_t b = field_value(in, s_fields[i].offset);
            if (a != b) {
                DBG_LOG("IN  %s: %u -> %u", s_fields[i].name, a, b);
            }
        }
    }
    s_last = *in;
    s_has_last = 1;

#if DEBUG_DUMP_PERIOD_MS > 0
    if ((uint32_t)(now_ms - s_last_dump_ms) >= DEBUG_DUMP_PERIOD_MS) {
        s_last_dump_ms = now_ms;
        Debug_DumpInputs(in);
    }
#else
    (void)now_ms;
    (void)s_last_dump_ms;
#endif
}

void Debug_LogCanFrame(DebugCanDir_t dir, uint32_t id, const uint8_t *data, uint8_t len)
{
    static const char *const dir_name[] = { "TX", "RX", "TX DESCARTADO" };

#if !DEBUG_CAN_VERBOSE
    if (dir != DBG_CAN_DROP) {
        return;
    }
#endif

    printf("[%8lu] CAN %s 0x%03lX [%u]", (unsigned long)HAL_GetTick(),
           dir_name[dir], (unsigned long)id, len);
    for (uint8_t i = 0; i < len; i++) {
        printf(" %02X", data[i]);
    }
    printf("\r\n");
}

#else /* DEBUG_MODE == 0: stubs vazios ------------------------------------- */

void Debug_Init(void) {}
void Debug_LogTransition(State_t from, State_t to) { (void)from; (void)to; }
void Debug_LogErrors(uint16_t error_mask) { (void)error_mask; }
void Debug_DumpInputs(const Inputs_t *in) { (void)in; }
void Debug_Periodic(const Inputs_t *in, uint32_t now_ms) { (void)in; (void)now_ms; }
void Debug_LogCanFrame(DebugCanDir_t dir, uint32_t id, const uint8_t *data, uint8_t len)
{
    (void)dir; (void)id; (void)data; (void)len;
}

#endif /* DEBUG_MODE */
