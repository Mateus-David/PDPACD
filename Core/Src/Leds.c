/**
 ******************************************************************************
 * @file    Leds.c
 * @brief   LEDs de status (padrão provisório, ver Leds.h).
 ******************************************************************************
 */

#include "Leds.h"
#include "main.h"
#include "app_config.h"

static void led_write(GPIO_TypeDef *port, uint16_t pin, uint8_t on)
{
    HAL_GPIO_WritePin(port, pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Leds_Update(State_t state, const Inputs_t *in, uint32_t now_ms)
{
    uint8_t heartbeat  = (uint8_t)((now_ms / LED_HEARTBEAT_MS) & 1U);
    uint8_t fast_blink = (uint8_t)((now_ms / LED_FAST_BLINK_MS) & 1U);
    uint8_t led2 = 0;
    uint8_t led3 = 0;

    switch (state) {
    case STATE_PRECHARGE: led2 = fast_blink; break;
    case STATE_RUNNING:   led2 = 1;          break;
    default:              led2 = 0;          break;
    }

    if (state == STATE_ERROR) {
        led3 = 1;
    } else if (in->bms_fault || in->imd_fault) {
        led3 = fast_blink;
    }

    led_write(STATUS_LED_1_GPIO_Port, STATUS_LED_1_Pin, heartbeat);
    led_write(STATUS_LED_2_GPIO_Port, STATUS_LED_2_Pin, led2);
    led_write(STATUS_LED_3_GPIO_Port, STATUS_LED_3_Pin, led3);
}
