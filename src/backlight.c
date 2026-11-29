#include "backlight.h"

#include "hal.h"

/* PA5 (LCD BL) не имеет таймерного AF на PY32F040, поэтому ШИМ сделана
 * программно, как в k1-fw: TIM7 генерирует update-события, DMA циклически
 * пишет SET/RESET в GPIOA->BSRR. 32 шага, ~20 кГц. */

#define RCC_BASE      0x40021000u
#define BL_RCC_AHBENR  (*(volatile uint32_t *)(RCC_BASE + 0x38u))
#define BL_RCC_APBENR1 (*(volatile uint32_t *)(RCC_BASE + 0x3Cu))
#define BL_RCC_APBENR2 (*(volatile uint32_t *)(RCC_BASE + 0x40u))

#define TIM7_BASE     0x40001400u
#define SYSCFG_BASE   0x40010000u
#define SYSCFG_CFGR4  (*(volatile uint32_t *)(SYSCFG_BASE + 0x0Cu))
#define DMA_CH7_BASE  0x40020080u

typedef struct {
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t SMCR;
    volatile uint32_t DIER;
    volatile uint32_t SR;
    volatile uint32_t EGR;
    volatile uint32_t CCMR1;
    volatile uint32_t CCMR2;
    volatile uint32_t CCER;
    volatile uint32_t CNT;
    volatile uint32_t PSC;
    volatile uint32_t ARR;
} TimRegs;

typedef struct {
    volatile uint32_t CCR;
    volatile uint32_t CNDTR;
    volatile uint32_t CPAR;
    volatile uint32_t CMAR;
} DmaChannel;

#define TIM7   ((TimRegs *)TIM7_BASE)
#define DMA7   ((DmaChannel *)DMA_CH7_BASE)

#define DMA_CCR_VALUE 0x2AB1u /* EN|DIR|CIRC|MINC|WORD/WORD|PL high */
#define PWM_SLICES    32u
#define TIM_ARR       36u /* 24 МГц / (37 * 32) ≈ 20.3 кГц */

#define BSRR_ON   (1u << 5)
#define BSRR_OFF  (1u << (5u + 16u))

static uint32_t s_duty[PWM_SLICES];
static uint8_t s_level;

/* Значения яркости 0..9, близко к таблице k1-fw. */
static const uint8_t LEVEL_VALUE[BACKLIGHT_LEVELS] = {
    0u, 6u, 16u, 32u, 56u, 88u, 128u, 176u, 220u, 255u,
};

static void pwm_stop(void)
{
    TIM7->CR1 &= ~1u;
    DMA7->CCR &= ~1u;
}

void backlight_init(void)
{
    BL_RCC_APBENR1 |= (1u << 5); /* TIM7 */
    BL_RCC_AHBENR |= 1u;         /* DMA1 */
    BL_RCC_APBENR2 |= 1u;        /* SYSCFG */

    /* DMA channel 7 remap живёт в CFGR4, поле 16..21 (как LL_SYSCFG_SetDMARemap). */
    SYSCFG_CFGR4 = (SYSCFG_CFGR4 & ~(0x3Fu << 16)) | (0x27u << 16);

    gpio_mode(GPIOA, 5u, PIN_MODE_OUTPUT);
    gpio_speed(GPIOA, 5u, PIN_SPEED_LOW); /* медленные фронты: меньше EMI в SI */
    gpio_set(GPIOA, 5u);

    TIM7->PSC = 0u;
    TIM7->ARR = TIM_ARR;
    TIM7->CNT = 0u;
    TIM7->CR1 = 0x0080u; /* ARPE */
    TIM7->DIER = 0x0100u; /* update DMA request */
    TIM7->EGR = 1u;       /* UG */

    DMA7->CCR = 0u;
    DMA7->CNDTR = PWM_SLICES;
    DMA7->CPAR = (uint32_t)&GPIOA->BSRR;
    DMA7->CMAR = (uint32_t)s_duty;
}

void backlight_set_level(uint8_t level)
{
    if (level >= BACKLIGHT_LEVELS) {
        level = BACKLIGHT_LEVELS - 1u;
    }
    s_level = level;

    uint16_t value = LEVEL_VALUE[level];
    if (value == 0u) {
        pwm_stop();
        gpio_clr(GPIOA, 5u);
        return;
    }
    if (value >= 255u) {
        pwm_stop();
        gpio_set(GPIOA, 5u);
        return;
    }

    uint8_t on = (uint8_t)(((uint16_t)value * PWM_SLICES + 127u) / 255u);
    pwm_stop();
    for (uint8_t i = 0u; i < PWM_SLICES; i++) {
        s_duty[i] = i < on ? BSRR_ON : BSRR_OFF;
    }
    DMA7->CNDTR = PWM_SLICES;
    DMA7->CCR = DMA_CCR_VALUE;
    TIM7->CNT = 0u;
    TIM7->CR1 |= 1u;
}

uint8_t backlight_level(void)
{
    return s_level;
}
