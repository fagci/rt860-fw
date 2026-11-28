#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    volatile uint32_t MODER;
    volatile uint32_t OTYPER;
    volatile uint32_t OSPEEDR;
    volatile uint32_t PUPDR;
    volatile uint32_t IDR;
    volatile uint32_t ODR;
    volatile uint32_t BSRR;
    volatile uint32_t LCKR;
    volatile uint32_t AFRL;
    volatile uint32_t AFRH;
    volatile uint32_t BRR;
} Gpio;

#define GPIOA ((Gpio *)0x50000000u)
#define GPIOB ((Gpio *)0x50000400u)
#define GPIOC ((Gpio *)0x50000800u)
#define GPIOF ((Gpio *)0x50001400u)

#define RCC_IOPENR   (*(volatile uint32_t *)0x40021034u)
#define RCC_APBENR2  (*(volatile uint32_t *)0x40021040u)
#define RCC_APBENR1  (*(volatile uint32_t *)0x4002103Cu)
#define RCC_APBRSTR2 (*(volatile uint32_t *)0x40021030u)

#define SYST_CSR   (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR   (*(volatile uint32_t *)0xE000E014u)
#define SYST_CVR   (*(volatile uint32_t *)0xE000E018u)

#define PIN(n) (1u << (n))

#define PIN_MODE_INPUT  0u
#define PIN_MODE_OUTPUT 1u
#define PIN_MODE_AF     2u
#define PIN_MODE_ANALOG 3u

#define PIN_PULL_NONE 0u
#define PIN_PULL_UP   1u
#define PIN_PULL_DOWN 2u

#define PIN_SPEED_LOW 0u
#define PIN_SPEED_MEDIUM 1u
#define PIN_SPEED_HIGH 2u
#define PIN_SPEED_VERY_HIGH 3u

void hal_init(void);
uint32_t millis(void);
void delay_cycles(uint32_t cycles);
void delay_us(uint32_t us);
void delay_ms(uint32_t ms);

void gpio_mode(Gpio *port, uint8_t pin, uint32_t mode);
void gpio_pull(Gpio *port, uint8_t pin, uint32_t pull);
void gpio_speed(Gpio *port, uint8_t pin, uint32_t speed);
void gpio_set(Gpio *port, uint8_t pin);
void gpio_clr(Gpio *port, uint8_t pin);
bool gpio_get(Gpio *port, uint8_t pin);
