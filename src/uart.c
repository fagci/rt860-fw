#include "uart.h"

#include "hal.h"

#define CPU_HZ 24000000u

#define UART_RX_SIZE 256u
#define UART_RX_MASK (UART_RX_SIZE - 1u)
#define UART_TX_SIZE 256u
#define UART_TX_MASK (UART_TX_SIZE - 1u)

#define USART1_IRQ 27u

typedef struct {
    volatile uint32_t SR;
    volatile uint32_t DR;
    volatile uint32_t BRR;
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t CR3;
    volatile uint32_t GTPR;
} UartRegs;

#define UART1 ((UartRegs *)0x40013800u)

#define USART_SR_PE   (1u << 0)
#define USART_SR_FE   (1u << 1)
#define USART_SR_NE   (1u << 2)
#define USART_SR_ORE  (1u << 3)
#define USART_SR_RXNE (1u << 5)
#define USART_SR_TC   (1u << 6)
#define USART_SR_TXE  (1u << 7)

#define USART_CR1_RE     (1u << 2)
#define USART_CR1_TE     (1u << 3)
#define USART_CR1_RXNEIE (1u << 5)
#define USART_CR1_TXEIE  (1u << 7)
#define USART_CR1_UE     (1u << 13)

#define NVIC_IPR  ((volatile uint8_t *)0xE000E400u)
#define NVIC_ICPR (*(volatile uint32_t *)0xE000E280u)
#define NVIC_ISER (*(volatile uint32_t *)0xE000E100u)
#define NVIC_ICER (*(volatile uint32_t *)0xE000E180u)

static volatile uint8_t s_rx[UART_RX_SIZE];
static volatile uint16_t s_rx_head;
static volatile uint16_t s_rx_tail;
static volatile uint32_t s_rx_dropped;

static volatile uint8_t s_tx[UART_TX_SIZE];
static volatile uint16_t s_tx_head;
static volatile uint16_t s_tx_tail;

static volatile bool s_ready;
static volatile bool s_rx_paused;

static uint32_t irq_save(void)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask" : "=r"(primask));
    __asm volatile("cpsid i" ::: "memory");
    return primask;
}

static void irq_restore(uint32_t primask)
{
    __asm volatile("msr primask, %0" :: "r"(primask) : "memory");
}

void uart_init(uint32_t baud)
{
    if (baud == 0u) {
        baud = UART_BAUD_DEFAULT;
    }

    s_ready = false;
    s_rx_paused = false;
    s_rx_head = 0u;
    s_rx_tail = 0u;
    s_rx_dropped = 0u;
    s_tx_head = 0u;
    s_tx_tail = 0u;

    NVIC_ICER = PIN(USART1_IRQ);
    NVIC_ICPR = PIN(USART1_IRQ);

    RCC_IOPENR |= PIN(0);
    RCC_APBENR2 |= PIN(14); /* USART1EN */
    RCC_APBRSTR2 |= PIN(14);
    RCC_APBRSTR2 &= ~PIN(14);

    /* PA9/PA10 -> AF1 (USART1). */
    GPIOA->AFRH = (GPIOA->AFRH & ~(0xFFu << 4)) | (0x11u << 4);
    gpio_mode(GPIOA, 9, PIN_MODE_AF);
    gpio_mode(GPIOA, 10, PIN_MODE_AF);
    gpio_pull(GPIOA, 9, PIN_PULL_UP);
    gpio_pull(GPIOA, 10, PIN_PULL_UP);
    gpio_speed(GPIOA, 9, PIN_SPEED_LOW);
    gpio_speed(GPIOA, 10, PIN_SPEED_LOW);

    UART1->CR1 = 0u;
    UART1->CR2 = 0u;
    UART1->CR3 = 0u;

    uint32_t div = (CPU_HZ + baud / 2u) / baud;
    UART1->BRR = ((div / 16u) << 4) | (div % 16u);

    UART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE |
                 USART_CR1_RXNEIE;

    s_ready = true;

    NVIC_IPR[USART1_IRQ] = 0xC0u;
    NVIC_ISER = PIN(USART1_IRQ);
}

void uart_putc(char c)
{
    if (!s_ready) {
        return;
    }

    uint16_t next = (uint16_t)((s_tx_head + 1u) & UART_TX_MASK);
    while (next == s_tx_tail) {
        __asm volatile("wfi");
        next = (uint16_t)((s_tx_head + 1u) & UART_TX_MASK);
    }

    uint32_t primask = irq_save();
    s_tx[s_tx_head] = (uint8_t)c;
    s_tx_head = next;
    UART1->CR1 |= USART_CR1_TXEIE;
    irq_restore(primask);
}

void uart_write(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    while (len--) {
        uart_putc((char)*p++);
    }
}

void uart_puts(const char *s)
{
    while (*s) {
        uart_putc(*s++);
    }
}

bool uart_tx_idle(void)
{
    if (!s_ready) {
        return true;
    }
    return s_tx_head == s_tx_tail && (UART1->SR & USART_SR_TC) != 0u;
}

void uart_flush(void)
{
    if (!s_ready) {
        return;
    }
    while (s_tx_head != s_tx_tail) {
    }
    while (!(UART1->SR & USART_SR_TC)) {
    }
}

int uart_getc(void)
{
    uint16_t tail = s_rx_tail;
    if (tail == s_rx_head) {
        return -1;
    }

    int c = s_rx[tail];
    s_rx_tail = (uint16_t)((tail + 1u) & UART_RX_MASK);
    return c;
}

size_t uart_read(void *dst, size_t cap)
{
    uint8_t *p = (uint8_t *)dst;
    size_t n = 0u;

    while (n < cap) {
        int c = uart_getc();
        if (c < 0) {
            break;
        }
        p[n++] = (uint8_t)c;
    }
    return n;
}

size_t uart_available(void)
{
    return (size_t)((uint16_t)(s_rx_head - s_rx_tail) & UART_RX_MASK);
}

uint32_t uart_rx_dropped(void)
{
    return s_rx_dropped;
}

void uart_rx_pause(void)
{
    if (!s_ready || s_rx_paused) {
        return;
    }

    uint32_t primask = irq_save();
    s_rx_paused = true;
    UART1->CR1 &= ~USART_CR1_RXNEIE;
    irq_restore(primask);
}

void uart_rx_resume(void)
{
    if (!s_ready || !s_rx_paused) {
        return;
    }

    uint32_t primask = irq_save();
    /* Сбросить RXNE/ошибки, накопившиеся за время паузы. */
    (void)UART1->SR;
    (void)UART1->DR;
    UART1->CR1 |= USART_CR1_RXNEIE;
    s_rx_paused = false;
    irq_restore(primask);
}

void uart_debug(uint32_t *cr1, uint32_t *brr, uint32_t *sr)
{
    *cr1 = UART1->CR1;
    *brr = UART1->BRR;
    *sr = UART1->SR;
}

void USART1_IRQHandler(void)
{
    uint32_t sr = UART1->SR;

    if (sr & (USART_SR_PE | USART_SR_FE | USART_SR_NE | USART_SR_ORE |
              USART_SR_RXNE)) {
        uint8_t b = (uint8_t)UART1->DR;
        if (sr & USART_SR_RXNE) {
            uint16_t next = (uint16_t)((s_rx_head + 1u) & UART_RX_MASK);
            if (next != s_rx_tail) {
                s_rx[s_rx_head] = b;
                s_rx_head = next;
            } else {
                s_rx_dropped++;
            }
        }
    }

    if ((UART1->CR1 & USART_CR1_TXEIE) && (sr & USART_SR_TXE)) {
        if (s_tx_tail != s_tx_head) {
            UART1->DR = s_tx[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1u) & UART_TX_MASK);
        }
        if (s_tx_tail == s_tx_head) {
            UART1->CR1 &= ~USART_CR1_TXEIE;
        }
    }
}
