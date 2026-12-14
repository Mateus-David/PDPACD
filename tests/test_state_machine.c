/**
 ******************************************************************************
 * @file    test_state_machine.c
 * @brief   Testes da máquina de estados no PC (sem placa, sem HAL).
 *
 * Compilar e rodar (na raiz do projeto, com gcc do MSYS2/MinGW ou Linux):
 *     gcc -std=c11 -Wall -Wextra -ICore/Inc tests/test_state_machine.c \
 *         Core/Src/State_Machine.c -o tests/build/test_sm && tests/build/test_sm
 *
 * Cada teste simula a planta: as contatoras seguem os sinais SAFETY_OK e
 * BUS_CHARGED com um atraso mecânico configurável (RELAY_MS), e a máquina de
 * estados é executada a cada 1 ms, como no firmware.
 ******************************************************************************
 */

#include <stdio.h>
#include <string.h>
#include "State_Machine.h"
#include "app_config.h"

/* -------------------------------------------------------------------------- */
/*  Mini framework                                                            */
/* -------------------------------------------------------------------------- */

static int g_failures = 0;
static int g_checks   = 0;

#define CHECK(cond, ...)                                                     \
    do {                                                                     \
        g_checks++;                                                          \
        if (!(cond)) {                                                       \
            g_failures++;                                                    \
            printf("  FALHOU %s:%d: ", __FILE__, __LINE__);                  \
            printf(__VA_ARGS__);                                             \
            printf("\n");                                                    \
        }                                                                    \
    } while (0)

#define CHECK_STATE(expected)                                                \
    CHECK(SM_GetState() == (expected), "estado %s, esperado %s (t=%lu)",     \
          SM_StateName(SM_GetState()), SM_StateName(expected),               \
          (unsigned long)(g_now - g_t0))

#define CHECK_ERROR(code)                                                    \
    CHECK(SM_GetErrorMask() & ERROR_BIT(code), "erro %s ausente (mask=0x%04X)", \
          SM_ErrorName(code), SM_GetErrorMask())

/* -------------------------------------------------------------------------- */
/*  Simulação da planta                                                       */
/* -------------------------------------------------------------------------- */

#define RELAY_MS 20U   /* Tempo mecânico simulado das contatoras. */

static Inputs_t g_in;
static uint32_t g_now;
static uint32_t g_t0;

/* Contatoras: seguem o comando com atraso, a menos que "soldadas"/"travadas". */
static int g_airm_stuck = -1;   /* -1 = normal, 0 = travada aberta, 1 = soldada */
static int g_airp_stuck = -1;
static uint32_t g_airm_cmd_since, g_airp_cmd_since;
static uint8_t  g_airm_cmd, g_airp_cmd;

static void plant_update(void)
{
    uint8_t airm_cmd = g_in.safety_ok;
    uint8_t airp_cmd = (uint8_t)(g_in.safety_ok && g_in.bus_charged);

    if (airm_cmd != g_airm_cmd) { g_airm_cmd = airm_cmd; g_airm_cmd_since = g_now; }
    if (airp_cmd != g_airp_cmd) { g_airp_cmd = airp_cmd; g_airp_cmd_since = g_now; }

    if (g_airm_stuck >= 0)                         g_in.air_minus_closed = (uint8_t)g_airm_stuck;
    else if (g_now - g_airm_cmd_since >= RELAY_MS) g_in.air_minus_closed = g_airm_cmd;

    if (g_airp_stuck >= 0)                         g_in.air_plus_closed = (uint8_t)g_airp_stuck;
    else if (g_now - g_airp_cmd_since >= RELAY_MS) g_in.air_plus_closed = g_airp_cmd;
}

/** Avança `ms` milissegundos, executando a máquina a cada 1 ms. */
static void run_ms(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        g_now++;
        plant_update();
        SM_Run(&g_in, g_now);
    }
}

/** Condição inicial "tudo ok", AIRs abertas, shutdown aberto. */
static void reset_world(uint32_t start_ms)
{
    memset(&g_in, 0, sizeof(g_in));
    g_in.dc_connect  = 1;
    g_in.bat_sensing = 230;
    g_in.dc_bus_ref  = 0;
    g_in.adc_ready   = 1;
    g_airm_stuck = g_airp_stuck = -1;
    g_airm_cmd = g_airp_cmd = 0;
    g_now = g_t0 = start_ms;
    g_airm_cmd_since = g_airp_cmd_since = start_ms;
    SM_Init(g_now);
}

/** Leva o sistema até RUNNING pelo caminho normal. */
static void go_to_running(void)
{
    run_ms(SETUP_SETTLE_MS + 1);
    g_in.safety_ok = 1;
    run_ms(10);
    g_in.dc_bus_ref = 180;
    run_ms(2000);
    g_in.bus_charged = 1;
    run_ms(50);
}

/* -------------------------------------------------------------------------- */
/*  Testes                                                                    */
/* -------------------------------------------------------------------------- */

static void test_happy_path(void)
{
    puts("caminho normal: SETUP -> SAFETY_OFF -> PRECHARGE -> RUNNING");
    reset_world(1000);

    CHECK(SM_IsFaultOutputActive(), "UC_FAULT deveria estar em falha no SETUP");
    run_ms(SETUP_SETTLE_MS - 5);
    CHECK_STATE(STATE_SETUP);
    CHECK(SM_IsFaultOutputActive(), "UC_FAULT deveria estar em falha no SETUP");
    run_ms(10);
    CHECK_STATE(STATE_SAFETY_OFF);
    CHECK(!SM_IsFaultOutputActive(), "UC_FAULT deveria sair de falha apos o SETUP");

    g_in.safety_ok = 1;
    run_ms(1);
    CHECK_STATE(STATE_PRECHARGE);

    g_in.dc_bus_ref = 180;
    run_ms(3000);
    CHECK_STATE(STATE_PRECHARGE);

    g_in.bus_charged = 1;
    run_ms(1);
    CHECK_STATE(STATE_RUNNING);
    run_ms(1000);
    CHECK_STATE(STATE_RUNNING);
    CHECK(SM_GetErrorMask() == 0, "nenhum erro esperado, mask=0x%04X", SM_GetErrorMask());
    CHECK(g_in.air_plus_closed && g_in.air_minus_closed, "AIRs deveriam estar fechadas");
    CHECK(!SM_IsFaultOutputActive(), "UC_FAULT nao deveria estar ativo");
}

static void test_setup_failures(void)
{
    puts("setup: DC_CONNECT desligado -> ERROR");
    reset_world(0);
    g_in.dc_connect = 0;
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_DC_CONNECT_OFF);
    CHECK(SM_GetFirstError() == ERROR_DC_CONNECT_OFF, "primeiro erro errado");
    CHECK(SM_IsFaultOutputActive(), "UC_FAULT deveria estar ativo");

    puts("setup: BAT_SENSING baixo -> ERROR");
    reset_world(0);
    g_in.bat_sensing = BAT_SENSING_THRESHOLD;
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_BAT_SENSING_LOW);

    puts("setup: AIR+ soldada -> ERROR");
    reset_world(0);
    g_airp_stuck = 1;
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_AIR_CLOSED_AT_SETUP);

    puts("setup: SAFETY_OK alto com UC_FAULT em falha -> ERROR");
    reset_world(0);
    g_in.safety_ok = 1;
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_SAFETY_OK_AT_SETUP);

    puts("setup: ADC sem amostras -> ERROR");
    reset_world(0);
    g_in.adc_ready = 0;
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_ADC_NOT_READY);
}

static void test_setup_waits_bms_imd(void)
{
    puts("setup: BMS/IMD em falha -> aguarda em SETUP (sem ERROR)");
    reset_world(0);
    g_in.bms_fault = 1;
    g_in.imd_fault = 1;
    run_ms(2000);
    CHECK_STATE(STATE_SETUP);
    CHECK(SM_IsWaitingBmsImd(), "deveria sinalizar espera por BMS/IMD");
    CHECK(SM_GetErrorMask() == 0, "BMS/IMD nao devem gerar erro no setup");

    g_in.bms_fault = 0;
    run_ms(5);
    CHECK_STATE(STATE_SETUP);
    g_in.imd_fault = 0;
    run_ms(1);
    CHECK_STATE(STATE_SAFETY_OFF);
}

static void test_precharge_slow(void)
{
    puts("pre-carga: DC_BUS_REF < 50% em 5 s -> ERROR_PRECHARGE_SLOW");
    reset_world(0);
    run_ms(SETUP_SETTLE_MS + 1);
    g_in.safety_ok = 1;
    run_ms(1);
    CHECK_STATE(STATE_PRECHARGE);
    g_in.dc_bus_ref = 100;              /* 100/230 = 43% */
    run_ms(PRECHARGE_CHECK_MS - 2);
    CHECK_STATE(STATE_PRECHARGE);
    run_ms(2);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_PRECHARGE_SLOW);
    CHECK(SM_GetFaultState() == STATE_PRECHARGE, "falha deveria ser em PRECHARGE");
}

static void test_precharge_timeout(void)
{
    puts("pre-carga: BUS_CHARGED nao sobe em 10 s -> ERROR_PRECHARGE_TIMEOUT");
    reset_world(0);
    run_ms(SETUP_SETTLE_MS + 1);
    g_in.safety_ok = 1;
    run_ms(1);
    g_in.dc_bus_ref = 150;              /* 65%: passa no teste de 5 s */
    run_ms(PRECHARGE_CHECK_MS + 10);
    CHECK_STATE(STATE_PRECHARGE);
    run_ms(PRECHARGE_TIMEOUT_MS - PRECHARGE_CHECK_MS - 20);
    CHECK_STATE(STATE_PRECHARGE);
    run_ms(20);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_PRECHARGE_TIMEOUT);
    CHECK(!(SM_GetErrorMask() & ERROR_BIT(ERROR_PRECHARGE_SLOW)), "nao deveria acusar SLOW");
}

static void test_precharge_abort(void)
{
    puts("pre-carga: SAFETY_OK cai -> SAFETY_OFF (sem erro)");
    reset_world(0);
    run_ms(SETUP_SETTLE_MS + 1);
    g_in.safety_ok = 1;
    run_ms(500);
    CHECK_STATE(STATE_PRECHARGE);
    g_in.safety_ok = 0;
    run_ms(1);
    CHECK_STATE(STATE_SAFETY_OFF);
    run_ms(500);
    CHECK_STATE(STATE_SAFETY_OFF);
    CHECK(SM_GetErrorMask() == 0, "nenhum erro esperado, mask=0x%04X", SM_GetErrorMask());
}

static void test_plausibility_air_minus(void)
{
    puts("plausibilidade: AIR- nao fecha -> ERROR apos PLAUS_DELAY_MS");
    reset_world(0);
    run_ms(SETUP_SETTLE_MS + 1);
    g_airm_stuck = 0;
    g_in.safety_ok = 1;
    run_ms(PLAUS_DELAY_MS - 1);
    CHECK_STATE(STATE_PRECHARGE);
    run_ms(2);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_PLAUS_AIR_MINUS);
}

static void test_plausibility_air_plus_welded(void)
{
    puts("plausibilidade: AIR+ soldada apos RUNNING -> ERROR");
    reset_world(0);
    go_to_running();
    CHECK_STATE(STATE_RUNNING);
    g_airp_stuck = 1;
    g_in.safety_ok = 0;
    run_ms(1);
    CHECK_STATE(STATE_SAFETY_OFF);
    run_ms(PLAUS_DELAY_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_PLAUS_AIR_PLUS);
    CHECK(!(SM_GetErrorMask() & ERROR_BIT(ERROR_PLAUS_AIR_MINUS)), "AIR- estava ok");
}

static void test_shutdown_with_charged_bus(void)
{
    puts("RUNNING: shutdown abre com barramento carregado -> SAFETY_OFF sem falso erro");
    reset_world(0);
    go_to_running();
    g_in.safety_ok = 0;                 /* BUS_CHARGED continua 1 por um tempo */
    run_ms(1);
    CHECK_STATE(STATE_SAFETY_OFF);
    run_ms(2000);
    g_in.bus_charged = 0;
    run_ms(2000);
    CHECK_STATE(STATE_SAFETY_OFF);
    CHECK(SM_GetErrorMask() == 0, "nenhum erro esperado, mask=0x%04X", SM_GetErrorMask());

    puts("SAFETY_OFF -> nova pre-carga apos descarregar");
    g_in.safety_ok = 1;
    run_ms(1);
    CHECK_STATE(STATE_PRECHARGE);
}

static void test_running_exits(void)
{
    puts("RUNNING: BMS em falha -> SAFETY_OFF");
    reset_world(0);
    go_to_running();
    g_in.bms_fault = 1;
    run_ms(1);
    CHECK_STATE(STATE_SAFETY_OFF);

    puts("RUNNING: BUS_CHARGED cai -> SAFETY_OFF");
    reset_world(0);
    go_to_running();
    g_in.bus_charged = 0;
    run_ms(1);
    CHECK_STATE(STATE_SAFETY_OFF);
    run_ms(PLAUS_DELAY_MS * 2);
    CHECK(SM_GetErrorMask() == 0, "nenhum erro esperado, mask=0x%04X", SM_GetErrorMask());
}

static void test_discharge(void)
{
    puts("descarga: HV_ON cai antes de DISCHARGE_TIMEOUT_MS -> sem erro");
    reset_world(0);
    g_in.hv_on = 1;
    go_to_running();
    g_in.safety_ok = 0;
    g_in.bus_charged = 0;
    run_ms(DISCHARGE_TIMEOUT_MS - 10);
    CHECK_STATE(STATE_SAFETY_OFF);
    g_in.hv_on = 0;
    run_ms(5000);
    CHECK_STATE(STATE_SAFETY_OFF);
    CHECK(SM_GetErrorMask() == 0, "nenhum erro esperado, mask=0x%04X", SM_GetErrorMask());

    puts("descarga: HV_ON alto por mais de DISCHARGE_TIMEOUT_MS -> ERROR");
    reset_world(0);
    g_in.hv_on = 1;
    go_to_running();
    g_in.safety_ok = 0;
    g_in.bus_charged = 0;
    run_ms(DISCHARGE_TIMEOUT_MS - 1);
    CHECK_STATE(STATE_SAFETY_OFF);
    run_ms(2);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_DISCHARGE_TIMEOUT);
    CHECK(SM_GetFaultState() == STATE_SAFETY_OFF, "falha deveria ser em SAFETY_OFF");

    puts("descarga: HV residual logo apos o boot tambem e verificada");
    reset_world(0);
    g_in.hv_on = 1;
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_SAFETY_OFF);
    run_ms(DISCHARGE_TIMEOUT_MS + 1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_DISCHARGE_TIMEOUT);
}

static void test_remote_reset_rules(void)
{
    puts("reset remoto: aceito em SETUP/SAFETY_OFF/ERROR, negado em PRECHARGE/RUNNING");
    reset_world(0);
    CHECK(SM_IsRemoteResetAllowed(), "SETUP deveria aceitar reset");
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK(SM_IsRemoteResetAllowed(), "SAFETY_OFF deveria aceitar reset");
    g_in.safety_ok = 1;
    run_ms(10);
    CHECK_STATE(STATE_PRECHARGE);
    CHECK(!SM_IsRemoteResetAllowed(), "PRECHARGE deveria negar reset");
    g_in.dc_bus_ref = 180;
    g_in.bus_charged = 1;
    run_ms(50);
    CHECK_STATE(STATE_RUNNING);
    CHECK(!SM_IsRemoteResetAllowed(), "RUNNING deveria negar reset");
    SM_RequestFault(ERROR_CAN_SHUTDOWN);
    run_ms(1);
    CHECK_STATE(STATE_ERROR);
    CHECK(SM_IsRemoteResetAllowed(), "ERROR deveria aceitar reset");
}

static void test_can_shutdown_latched(void)
{
    puts("CAN shutdown em RUNNING -> ERROR travado");
    reset_world(0);
    go_to_running();
    SM_RequestFault(ERROR_CAN_SHUTDOWN);
    run_ms(1);
    CHECK_STATE(STATE_ERROR);
    CHECK_ERROR(ERROR_CAN_SHUTDOWN);
    CHECK(SM_GetFaultState() == STATE_RUNNING, "falha deveria ser em RUNNING");

    /* Mesmo com tudo normal, ERROR só sai com reset. */
    g_in.safety_ok = 0;
    g_in.bus_charged = 0;
    run_ms(5000);
    CHECK_STATE(STATE_ERROR);

    puts("reset (SM_Init) -> volta a SETUP e segue para SAFETY_OFF");
    SM_Init(g_now);
    CHECK_STATE(STATE_SETUP);
    CHECK(SM_GetErrorMask() == 0, "reset deveria limpar erros");
    run_ms(SETUP_SETTLE_MS + 1);
    CHECK_STATE(STATE_SAFETY_OFF);
}

static void test_tick_overflow(void)
{
    puts("contador de ms com overflow (49,7 dias) durante a pre-carga");
    reset_world(0xFFFFFFFFu - 3000u);
    go_to_running();
    CHECK_STATE(STATE_RUNNING);
    CHECK(SM_GetErrorMask() == 0, "nenhum erro esperado, mask=0x%04X", SM_GetErrorMask());
}

int main(void)
{
    test_happy_path();
    test_setup_failures();
    test_setup_waits_bms_imd();
    test_precharge_slow();
    test_precharge_timeout();
    test_precharge_abort();
    test_plausibility_air_minus();
    test_plausibility_air_plus_welded();
    test_shutdown_with_charged_bus();
    test_running_exits();
    test_discharge();
    test_remote_reset_rules();
    test_can_shutdown_latched();
    test_tick_overflow();

    printf("\n%d verificacoes, %d falhas\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
