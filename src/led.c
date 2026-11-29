#include "hal.h"
#include "led.h"

/* PA13 — красный, PA14 — зелёный (проверено на живом 2026-11-29,
   в rt880-fw порядок обратный). Оба активны высоким уровнем. */
#define LED_RED_PIN   13u
#define LED_GREEN_PIN 14u

static void led_write(uint8_t pin, bool on)
{
    if (on) {
        gpio_set(GPIOA, pin);
    } else {
        gpio_clr(GPIOA, pin);
    }
}

void led_init(void)
{
    RCC_IOPENR |= PIN(0);

    gpio_mode(GPIOA, LED_GREEN_PIN, PIN_MODE_OUTPUT);
    gpio_mode(GPIOA, LED_RED_PIN, PIN_MODE_OUTPUT);
    gpio_pull(GPIOA, LED_GREEN_PIN, PIN_PULL_NONE);
    gpio_pull(GPIOA, LED_RED_PIN, PIN_PULL_NONE);
    gpio_speed(GPIOA, LED_GREEN_PIN, PIN_SPEED_LOW);
    gpio_speed(GPIOA, LED_RED_PIN, PIN_SPEED_LOW);

    led_green(false);
    led_red(false);
}

void led_green(bool on)
{
    led_write(LED_GREEN_PIN, on);
}

void led_red(bool on)
{
    led_write(LED_RED_PIN, on);
}
