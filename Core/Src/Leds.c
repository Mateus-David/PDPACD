/**
 ******************************************************************************
 * @file    Leds.c
 * @brief   LEDs de status e código de piscadas (ver tabela em Leds.h).
 ******************************************************************************
 */

#include "Leds.h"
#include "main.h"
#include "app_config.h"

static void led_write(GPIO_TypeDef *port, uint16_t pin, uint8_t on)
{
    HAL_GPIO_WritePin(port, pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/** Onda quadrada: 1 durante half_period_ms, 0 durante half_period_ms. */
static uint8_t square(uint32_t now_ms, uint32_t half_period_ms)
{
    return (uint8_t)(((now_ms / half_period_ms) & 1U) == 0U);
}

uint8_t Leds_BlinkCode(uint8_t n, uint32_t now_ms)
{
    if (n == 0U) {
        return 0;
    }
    uint32_t pulses_ms = (uint32_t)n * 2U * LED_CODE_PULSE_MS;
    uint32_t t = now_ms % (pulses_ms + LED_CODE_PAUSE_MS);

    if (t >= pulses_ms) {
        return 0;                                   /* Pausa entre repetições. */
    }
    return (uint8_t)(((t / LED_CODE_PULSE_MS) & 1U) == 0U);  /* Aceso na 1ª metade. */
}

void Leds_Update(State_t state, const Inputs_t *in, uint32_t now_ms)
{
    uint8_t led1 = square(now_ms, LED_HEARTBEAT_MS);
    uint8_t led2 = 0;
    uint8_t led3 = 0;

    /* LED2: alta tensão. */
    switch (state) {
    case STATE_PRECHARGE: led2 = square(now_ms, LED_FAST_BLINK_MS);              break;
    case STATE_RUNNING:   led2 = 1;                                             break;
    default:              led2 = in->hv_on ? square(now_ms, LED_SLOW_BLINK_MS) : 0; break;
    }

    /* LED3: falha. */
    if (state == STATE_ERROR) {
        led3 = Leds_BlinkCode((uint8_t)SM_GetFirstError(), now_ms);
    } else if (in->bms_fault || in->imd_fault) {
        led3 = square(now_ms, LED_FAST_BLINK_MS);
    } else if (state == STATE_SETUP) {
        led3 = 1;
    }

    led_write(STATUS_LED_1_GPIO_Port, STATUS_LED_1_Pin, led1);
    led_write(STATUS_LED_2_GPIO_Port, STATUS_LED_2_Pin, led2);
    led_write(STATUS_LED_3_GPIO_Port, STATUS_LED_3_Pin, led3);
}
