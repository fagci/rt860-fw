#include "hal.h"

#define CPU_HZ 24000000u

static uint32_t s_ms;

void hal_init(void)
{
    SYST_RVR = (CPU_HZ / 1000u) - 1u;
    SYST_CVR = 0u;
    SYST_CSR = 5u;
}

uint32_t millis(void)
{
    while (SYST_CSR & PIN(16)) {
        s_ms++;
    }
    return s_ms;
}

void delay_cycles(uint32_t cycles)
{
    while (cycles--) {
        __asm volatile("nop");
    }
}

void delay_us(uint32_t us)
{
    /* delay_cycles итерация ~5 тактов при 24 МГц: 5 итераций ≈ 1 мкс. */
    delay_cycles(us * 5u);
}

void delay_ms(uint32_t ms)
{
    uint32_t start = millis();
    while ((uint32_t)(millis() - start) < ms) {
    }
}

void gpio_mode(Gpio *port, uint8_t pin, uint32_t mode)
{
    uint32_t shift = (uint32_t)pin * 2u;
    port->MODER = (port->MODER & ~(3u << shift)) | (mode << shift);
}

void gpio_pull(Gpio *port, uint8_t pin, uint32_t pull)
{
    uint32_t shift = (uint32_t)pin * 2u;
    port->PUPDR = (port->PUPDR & ~(3u << shift)) | (pull << shift);
}

void gpio_speed(Gpio *port, uint8_t pin, uint32_t speed)
{
    uint32_t shift = (uint32_t)pin * 2u;
    port->OSPEEDR = (port->OSPEEDR & ~(3u << shift)) |
                    ((speed & 3u) << shift);
}

void gpio_set(Gpio *port, uint8_t pin)
{
    port->BSRR = PIN(pin);
}

void gpio_clr(Gpio *port, uint8_t pin)
{
    port->BRR = PIN(pin);
}

bool gpio_get(Gpio *port, uint8_t pin)
{
    return (port->IDR & PIN(pin)) != 0u;
}
