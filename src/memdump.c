#include "memdump.h"

#include "gfx.h"
#include "hal.h"
#include "uart.h"
#include "w25q.h"

static void send_u32(uint32_t value)
{
    uint8_t b[4];
    b[0] = (uint8_t)value;
    b[1] = (uint8_t)(value >> 8);
    b[2] = (uint8_t)(value >> 16);
    b[3] = (uint8_t)(value >> 24);
    uart_write(b, sizeof(b));
}

static void send_header(uint32_t jedec, uint32_t size, uint32_t error)
{
    static const uint8_t magic[4] = { 'R', 'T', 'D', '1' };
    uart_write(magic, sizeof(magic));
    send_u32(jedec);
    send_u32(size);
    send_u32(error);
}

static uint8_t dump_percent(uint32_t done, uint32_t total)
{
    if (total < 1024u) {
        return done >= total ? 100u : 0u;
    }

    uint32_t d = done >> 10;
    uint32_t t = total >> 10;
    if (t == 0u) {
        return 100u;
    }
    uint32_t percent = (d * 100u) / t;
    return percent > 100u ? 100u : (uint8_t)percent;
}

static void show_progress(uint32_t done, uint32_t total)
{
    gfx_bar(0, 30, 128u, 8u, dump_percent(done, total), 100u);
    gfx_flush();
}

void memdump_run(void)
{
    uart_rx_pause();

    if (!w25q_init()) {
        send_header(w25q_jedec(), 0u, 1u);
        uart_flush();
        gfx_clear();
        gfx_text(0, 0, "W25Q NOT FOUND");
        gfx_flush();
        delay_ms(800u);
        uart_rx_resume();
        return;
    }

    uint32_t size = w25q_size();
    send_header(w25q_jedec(), size, 0u);

    gfx_clear();
    gfx_text(0, 0, "DUMP W25Q");
    gfx_text(0, 10, "DO NOT PRESS PTT");
    show_progress(0u, size);

    uint8_t buf[256];
    uint32_t addr = 0u;
    uint32_t sum = 0u;

    while (addr < size) {
        uint32_t n = size - addr;
        if (n > sizeof(buf)) {
            n = sizeof(buf);
        }

        w25q_read(addr, buf, n);
        for (uint32_t i = 0u; i < n; i++) {
            sum += buf[i];
        }
        uart_write(buf, n);
        addr += n;

        if ((addr & 0x3FFFu) == 0u || addr == size) {
            show_progress(addr, size);
        }
    }

    send_u32(sum);
    uart_flush();

    gfx_clear();
    gfx_text(0, 0, "DUMP DONE");
    gfx_text(0, 10, "CHECK PC LOG");
    gfx_flush();
    delay_ms(600u);

    uart_rx_resume();
}
