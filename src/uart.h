#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UART_BAUD_DEFAULT 115200u

/* USART1 на PA9 (TX) / PA10 (RX), AF1. PA10 в alpha также PTT. */
void uart_init(uint32_t baud);

void uart_putc(char c);
void uart_write(const void *data, size_t len);
void uart_puts(const char *s);
void uart_flush(void);
bool uart_tx_idle(void);

/* -1, если буфер пуст. */
int uart_getc(void);
size_t uart_read(void *dst, size_t cap);
size_t uart_available(void);
uint32_t uart_rx_dropped(void);

/* Приём отключается, пока нажата PTT: PA10 прижат к земле. */
void uart_rx_pause(void);
void uart_rx_resume(void);

void uart_debug(uint32_t *cr1, uint32_t *brr, uint32_t *sr);
