#include <stdint.h>

#define RCC_IOPENR (*(volatile uint32_t *)0x40021034u)

#define GPIOA_MODER (*(volatile uint32_t *)0x50000000u)
#define GPIOA_BSRR  (*(volatile uint32_t *)0x50000018u)
#define GPIOF_MODER (*(volatile uint32_t *)0x50001400u)
#define GPIOF_BSRR  (*(volatile uint32_t *)0x50001418u)

#define LED_PA_MASK ((1u << 13) | (1u << 14))
#define BL_PF_MASK  (1u << 9)

static void delay(volatile uint32_t count)
{
    while (count--) {
        __asm volatile("nop");
    }
}

int main(void)
{
    RCC_IOPENR |= (1u << 0) | (1u << 5);

    GPIOA_MODER = (GPIOA_MODER & ~((3u << 26) | (3u << 28))) |
                  ((1u << 26) | (1u << 28));
    GPIOF_MODER = (GPIOF_MODER & ~(3u << 18)) | (1u << 18);

    for (;;) {
        GPIOA_BSRR = LED_PA_MASK;
        GPIOF_BSRR = BL_PF_MASK << 16;
        delay(2000000u);
        GPIOA_BSRR = LED_PA_MASK << 16;
        GPIOF_BSRR = BL_PF_MASK;
        delay(2000000u);
    }
}
