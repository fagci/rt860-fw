#include "cmd.h"

#include "battery.h"
#include "channels.h"
#include "hal.h"
#include "keys.h"
#include "memdump.h"
#include "uart.h"
#include "w25q.h"

#define CMD_MAX 24u
#define SCB_AIRCR (*(volatile uint32_t *)0xE000ED0Cu)

static char s_line[CMD_MAX];
static uint8_t s_len;

static void uart_hex8(uint8_t value)
{
    static const char hex[] = "0123456789ABCDEF";
    uart_putc(hex[value >> 4]);
    uart_putc(hex[value & 0x0Fu]);
}

static void uart_hex24(uint32_t value)
{
    uart_hex8((uint8_t)(value >> 16));
    uart_hex8((uint8_t)(value >> 8));
    uart_hex8((uint8_t)value);
}

static void uart_hex32(uint32_t value)
{
    uart_hex8((uint8_t)(value >> 24));
    uart_hex8((uint8_t)(value >> 16));
    uart_hex8((uint8_t)(value >> 8));
    uart_hex8((uint8_t)value);
}

static void uart_dec(uint32_t value)
{
    char buf[10];
    uint8_t n = 0u;
    do {
        buf[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && n < sizeof(buf));
    while (n) {
        uart_putc(buf[--n]);
    }
}

static bool line_is(const char *text)
{
    uint8_t i = 0u;
    while (i < s_len && text[i] && s_line[i] == text[i]) {
        i++;
    }
    return i == s_len && text[i] == 0;
}

static void system_reset(void)
{
    SCB_AIRCR = (0x05FAu << 16) | (1u << 2);
    for (;;) {
    }
}

static void cmd_id(void)
{
    w25q_init();
    uart_puts("RTID JEDEC=0x");
    uart_hex24(w25q_jedec());
    uart_puts(" SIZE=");
    uart_dec(w25q_size());
    uart_puts(" PRESENT=");
    uart_putc(w25q_present() ? '1' : '0');
    uart_puts("\n");
}

static void cmd_test(void)
{
    if (!w25q_init()) {
        uart_puts("RTTEST NOFLASH\n");
        return;
    }

    uint8_t data[16];
    w25q_read(0u, data, sizeof(data));
    uart_puts("RTTEST STATUS=0x");
    uart_hex8(w25q_status());
    uart_puts(" DATA=");
    for (uint8_t i = 0u; i < sizeof(data); i++) {
        uart_hex8(data[i]);
    }
    uart_puts("\n");
}

static void cmd_ptt(void)
{
    uart_puts("RTPTT PA10=");
    uart_putc(gpio_get(GPIOA, 10) ? '1' : '0');
    uart_puts(" KEY=");
    uart_dec(keys_current());
    uart_puts("\n");
}

static void cmd_uart(void)
{
    uint32_t cr1;
    uint32_t brr;
    uint32_t sr;
    uart_debug(&cr1, &brr, &sr);

    uart_puts("RTUART CR1=0x");
    uart_hex32(cr1);
    uart_puts(" BRR=0x");
    uart_hex32(brr);
    uart_puts(" SR=0x");
    uart_hex32(sr);
    uart_puts(" CFGR=0x");
    uart_hex32(*(volatile uint32_t *)0x40021008u);
    uart_puts(" ICSCR=0x");
    uart_hex32(*(volatile uint32_t *)0x40021004u);
    uart_puts("\n");
}

static void cmd_batt(void)
{
    (void)battery_update();
    uart_puts("RTBATT A0=");
    uart_dec(keys_adc_read_avg(0u));
    uart_puts(" A7=");
    uart_dec(keys_adc_read_avg(7u));
    uart_puts(" V=");
    uart_dec(battery_voltage_01v() / 10u);
    uart_putc('.');
    uart_putc((char)('0' + battery_voltage_01v() % 10u));
    uart_puts("V L=");
    uart_dec(battery_level());
    uart_puts(" CAL=");
    for (uint8_t i = 0u; i < 15u; i++) {
        uart_hex8(battery_calibration(i));
    }
    uart_puts(battery_valid() ? " OK\n" : " BAD\n");
}

static void cmd_ch(void)
{
    uart_puts("RTCH AREA=");
    uart_puts(chan_area_name());
    uart_puts(" ZONE=");
    uart_puts(chan_zone_name());
    uart_puts(" N=");
    uart_dec(chan_count());
    uart_puts("\n");

    uint16_t n = chan_count();
    if (n > 64u) {
        n = 64u;
    }
    for (uint16_t i = 0u; i < n; i++) {
        Channel ch;
        if (!chan_get(i, &ch)) {
            continue;
        }
        uart_puts("RTCH ");
        uart_dec(i);
        uart_puts(" SLOT=");
        uart_dec(ch.slot);
        uart_puts(" F=");
        uart_dec(ch.f10 / 100000u);
        uart_putc('.');
        uint32_t frac = ch.f10 % 100000u;
        for (uint32_t div = 10000u; div; div /= 10u) {
            uart_putc((char)('0' + (frac / div) % 10u));
        }
        uart_puts(" TONE=");
        uart_hex8((uint8_t)(ch.tone_rx >> 8));
        uart_hex8((uint8_t)ch.tone_rx);
        uart_puts(" FLAGS=");
        uart_hex8(ch.flags);
        uart_puts(" NAME=");
        if (ch.name[0]) {
            uart_puts(ch.name);
        } else {
            uart_putc('-');
        }
        uart_puts("\n");
    }
}

static void cmd_help(void)
{
    uart_puts("RTPING RTHELP RTID RTTEST RTPTT RTBATT RTCH RTUART RTDUMP RTBOOT RTRESET\n");
}

static void cmd_boot(void)
{
    uart_puts("RTHOLD PTT 5S\n");
    uart_flush();
    uart_rx_pause();

    uint32_t start = millis();
    uint32_t low_since = 0u;
    bool low = false;

    while ((uint32_t)(millis() - start) < 5000u) {
        if (!gpio_get(GPIOA, 10)) {
            if (!low) {
                low = true;
                low_since = millis();
            } else if ((uint32_t)(millis() - low_since) >= 100u) {
                system_reset();
            }
        } else {
            low = false;
        }
        delay_ms(1u);
    }

    uart_rx_resume();
    uart_puts("RTCANCEL\n");
}

static void cmd_reset(void)
{
    uart_puts("RTRESET\n");
    uart_flush();
    delay_ms(50u);
    system_reset();
}

static bool execute(void)
{
    s_line[s_len] = 0;

    bool redraw = false;
    if (line_is("RTDUMP")) {
        memdump_run();
        redraw = true;
    } else if (line_is("RTID")) {
        cmd_id();
    } else if (line_is("RTTEST")) {
        cmd_test();
    } else if (line_is("RTPTT")) {
        cmd_ptt();
    } else if (line_is("RTBATT")) {
        cmd_batt();
    } else if (line_is("RTCH")) {
        cmd_ch();
    } else if (line_is("RTUART")) {
        cmd_uart();
    } else if (line_is("RTPING")) {
        uart_puts("RTPONG\n");
    } else if (line_is("RTHELP")) {
        cmd_help();
    } else if (line_is("RTBOOT")) {
        cmd_boot();
    } else if (line_is("RTRESET")) {
        cmd_reset();
    } else if (s_len >= 2u && s_line[0] == 'R' && s_line[1] == 'T') {
        uart_puts("RTERR\n");
    }

    s_len = 0u;
    return redraw;
}

bool cmd_poll(void)
{
    bool redraw = false;
    int c;

    while ((c = uart_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            if (s_len && execute()) {
                redraw = true;
            }
        } else if (c >= 0x20 && c <= 0x7E) {
            if (s_len + 1u < CMD_MAX) {
                s_line[s_len++] = (char)c;
            } else {
                s_len = 0u;
            }
        }
    }
    return redraw;
}
