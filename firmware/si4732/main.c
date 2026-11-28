#include <stdbool.h>
#include <stdint.h>

void *memcpy(void *dst, const void *src, unsigned int n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--) {
        *d++ = *s++;
    }
    return dst;
}

void *memset(void *dst, int c, unsigned int n)
{
    unsigned char *d = dst;
    while (n--) {
        *d++ = (unsigned char)c;
    }
    return dst;
}

#define RCC_IOPENR (*(volatile uint32_t *)0x40021034u)

#define GPIOA_MODER  (*(volatile uint32_t *)0x50000000u)
#define GPIOA_OTYPER (*(volatile uint32_t *)0x50000004u)
#define GPIOA_PUPDR  (*(volatile uint32_t *)0x5000000Cu)
#define GPIOA_IDR    (*(volatile uint32_t *)0x50000010u)
#define GPIOA_BSRR   (*(volatile uint32_t *)0x50000018u)
#define GPIOA_BRR    (*(volatile uint32_t *)0x50000028u)

#define GPIOB_MODER  (*(volatile uint32_t *)0x50000400u)
#define GPIOB_OTYPER (*(volatile uint32_t *)0x50000404u)
#define GPIOB_PUPDR  (*(volatile uint32_t *)0x5000040Cu)
#define GPIOB_IDR    (*(volatile uint32_t *)0x50000410u)
#define GPIOB_BSRR   (*(volatile uint32_t *)0x50000418u)
#define GPIOB_BRR    (*(volatile uint32_t *)0x50000428u)

#define GPIOF_MODER  (*(volatile uint32_t *)0x50001400u)
#define GPIOF_BSRR   (*(volatile uint32_t *)0x50001418u)
#define GPIOF_BRR    (*(volatile uint32_t *)0x50001428u)

#define PIN(n) (1u << (n))

#define LCD_CS   PIN(12)
#define LCD_CLK  PIN(13)
#define LCD_RS   PIN(14)
#define LCD_DATA PIN(15)
#define LCD_RST  PIN(11)

#define I2C_SCL  PIN(8)
#define I2C_SDA  PIN(9)

#define SI_RST   PIN(1)
#define PIN_AMP  PIN(6)
#define PIN_BL   PIN(5)

#define MODE_IN  0u
#define MODE_OUT 1u

#define SI_ADDR   0x11u
#define SI_W      0x00u
#define SI_R      0x01u

static void delay(volatile uint32_t count)
{
    while (count--) {
        __asm volatile("nop");
    }
}

static void ms_delay(uint32_t ms)
{
    while (ms--) {
        delay(8000u);
    }
}

static void set_mode(volatile uint32_t *moder, uint8_t pin, uint32_t mode)
{
    uint32_t mask = 3u << (pin * 2u);
    *moder = (*moder & ~mask) | (mode << (pin * 2u));
}

static void lcd_delay(void)
{
    delay(10);
}

static void lcd_cmd(uint8_t value)
{
    GPIOB_BRR = LCD_RS;
    GPIOB_BRR = LCD_CS;
    for (uint8_t bit = 0; bit < 8; bit++) {
        GPIOB_BRR = LCD_CLK;
        if (value & 0x80u) {
            GPIOB_BSRR = LCD_DATA;
        } else {
            GPIOB_BRR = LCD_DATA;
        }
        lcd_delay();
        GPIOB_BSRR = LCD_CLK;
        lcd_delay();
        value <<= 1;
    }
    GPIOB_BSRR = LCD_CS;
}

static void lcd_data(uint8_t value)
{
    GPIOB_BSRR = LCD_RS;
    GPIOB_BRR = LCD_CS;
    for (uint8_t bit = 0; bit < 8; bit++) {
        GPIOB_BRR = LCD_CLK;
        if (value & 1u) {
            GPIOB_BSRR = LCD_DATA;
        } else {
            GPIOB_BRR = LCD_DATA;
        }
        lcd_delay();
        GPIOB_BSRR = LCD_CLK;
        lcd_delay();
        value >>= 1;
    }
    GPIOB_BSRR = LCD_CS;
}

static void lcd_pos(uint8_t page, uint8_t col)
{
    lcd_cmd((uint8_t)(0xB7u - page));
    lcd_cmd((uint8_t)(0x10u | (col >> 4)));
    lcd_cmd((uint8_t)(col & 0x0Fu));
}

static void lcd_fill(uint8_t value)
{
    for (uint8_t page = 0; page < 8; page++) {
        lcd_pos(page, 0);
        for (uint8_t col = 0; col < 128; col++) {
            lcd_data(value);
        }
    }
}

static const uint8_t font5x7[][5] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00 }, /* space */
    { 0x00, 0x00, 0x5F, 0x00, 0x00 }, /* ! */
    { 0x00, 0x07, 0x00, 0x07, 0x00 }, /* " */
    { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, /* # */
    { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, /* $ */
    { 0x23, 0x13, 0x08, 0x64, 0x62 }, /* % */
    { 0x36, 0x49, 0x55, 0x22, 0x50 }, /* & */
    { 0x00, 0x05, 0x03, 0x00, 0x00 }, /* ' */
    { 0x00, 0x1C, 0x22, 0x41, 0x00 }, /* ( */
    { 0x00, 0x41, 0x22, 0x1C, 0x00 }, /* ) */
    { 0x14, 0x08, 0x3E, 0x08, 0x14 }, /* * */
    { 0x08, 0x08, 0x3E, 0x08, 0x08 }, /* + */
    { 0x00, 0x50, 0x30, 0x00, 0x00 }, /* , */
    { 0x08, 0x08, 0x08, 0x08, 0x08 }, /* - */
    { 0x00, 0x60, 0x60, 0x00, 0x00 }, /* . */
    { 0x20, 0x10, 0x08, 0x04, 0x02 }, /* / */
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, /* 0 */
    { 0x00, 0x42, 0x7F, 0x40, 0x00 }, /* 1 */
    { 0x42, 0x61, 0x51, 0x49, 0x46 }, /* 2 */
    { 0x21, 0x41, 0x45, 0x4B, 0x31 }, /* 3 */
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, /* 4 */
    { 0x27, 0x45, 0x45, 0x45, 0x39 }, /* 5 */
    { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, /* 6 */
    { 0x01, 0x71, 0x09, 0x05, 0x03 }, /* 7 */
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, /* 8 */
    { 0x06, 0x49, 0x49, 0x29, 0x1E }, /* 9 */
    { 0x00, 0x36, 0x36, 0x00, 0x00 }, /* : */
    { 0x00, 0x56, 0x36, 0x00, 0x00 }, /* ; */
    { 0x08, 0x14, 0x22, 0x41, 0x00 }, /* < */
    { 0x14, 0x14, 0x14, 0x14, 0x14 }, /* = */
    { 0x00, 0x41, 0x22, 0x14, 0x08 }, /* > */
    { 0x02, 0x01, 0x51, 0x09, 0x06 }, /* ? */
    { 0x32, 0x49, 0x79, 0x41, 0x3E }, /* @ */
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, /* A */
    { 0x7F, 0x49, 0x49, 0x49, 0x36 }, /* B */
    { 0x3E, 0x41, 0x41, 0x41, 0x22 }, /* C */
    { 0x7F, 0x41, 0x41, 0x22, 0x1C }, /* D */
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, /* E */
    { 0x7F, 0x09, 0x09, 0x09, 0x01 }, /* F */
    { 0x3E, 0x41, 0x49, 0x49, 0x7A }, /* G */
    { 0x7F, 0x08, 0x08, 0x08, 0x7F }, /* H */
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, /* I */
    { 0x20, 0x40, 0x41, 0x3F, 0x01 }, /* J */
    { 0x7F, 0x08, 0x14, 0x22, 0x41 }, /* K */
    { 0x7F, 0x40, 0x40, 0x40, 0x40 }, /* L */
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, /* M */
    { 0x7F, 0x04, 0x08, 0x10, 0x7F }, /* N */
    { 0x3E, 0x41, 0x41, 0x41, 0x3E }, /* O */
    { 0x7F, 0x09, 0x09, 0x09, 0x06 }, /* P */
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, /* Q */
    { 0x7F, 0x09, 0x19, 0x29, 0x46 }, /* R */
    { 0x46, 0x49, 0x49, 0x49, 0x31 }, /* S */
    { 0x01, 0x01, 0x7F, 0x01, 0x01 }, /* T */
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, /* U */
    { 0x1F, 0x20, 0x40, 0x20, 0x1F }, /* V */
    { 0x3F, 0x40, 0x38, 0x40, 0x3F }, /* W */
    { 0x63, 0x14, 0x08, 0x14, 0x63 }, /* X */
    { 0x07, 0x08, 0x70, 0x08, 0x07 }, /* Y */
    { 0x61, 0x51, 0x49, 0x45, 0x43 }, /* Z */
};

static const uint8_t *lcd_glyph(char c)
{
    if (c < ' ' || c > 'Z') {
        return font5x7[0];
    }
    return font5x7[c - ' '];
}

static void lcd_draw_char(uint8_t page, uint8_t col, char c)
{
    const uint8_t *glyph = lcd_glyph(c);
    lcd_pos(page, col);
    for (uint8_t i = 0; i < 5; i++) {
        lcd_data(glyph[i]);
    }
    lcd_data(0x00);
}

static void lcd_draw_string(uint8_t page, uint8_t col, const char *text)
{
    while (*text) {
        lcd_draw_char(page, col, *text++);
        col += 6;
    }
}

static void lcd_put_hex8(uint8_t page, uint8_t col, uint8_t value)
{
    static const char hex[] = "0123456789ABCDEF";
    lcd_draw_char(page, col, hex[(value >> 4) & 0x0Fu]);
    lcd_draw_char(page, col + 6, hex[value & 0x0Fu]);
}

static const uint16_t pow10[5] = { 1u, 10u, 100u, 1000u, 10000u };

static void lcd_put_dec(uint8_t page, uint8_t col, uint16_t value, uint8_t digits)
{
    for (uint8_t i = 0; i < digits; i++) {
        uint16_t div = pow10[digits - 1u - i];
        uint8_t d = 0;
        while (value >= div) {
            value = (uint16_t)(value - div);
            d++;
        }
        lcd_draw_char(page, col, (char)('0' + d));
        col += 6;
    }
}

static uint16_t div10(uint16_t value)
{
    uint16_t q = 0;
    while (value >= 10u) {
        value = (uint16_t)(value - 10u);
        q++;
    }
    return q;
}

static void lcd_put_freq(uint8_t page, uint8_t col, uint16_t f10k)
{
    uint16_t whole = 0;
    uint16_t rest = f10k;
    while (rest >= 100u) {
        rest = (uint16_t)(rest - 100u);
        whole++;
    }
    uint16_t tenth = div10(f10k);
    while (tenth >= 10u) {
        tenth = (uint16_t)(tenth - 10u);
    }
    lcd_put_dec(page, col, whole, 3);
    lcd_draw_char(page, col + 18, '.');
    lcd_draw_char(page, col + 24, (char)('0' + tenth));
}

static void lcd_init(void)
{
    GPIOB_BRR = LCD_RST;
    delay(200000u);
    GPIOB_BSRR = LCD_RST;
    delay(200000u);

    lcd_cmd(0xE2);
    delay(200000u);
    lcd_cmd(0x2C);
    delay(200000u);
    lcd_cmd(0x2E);
    delay(200000u);
    lcd_cmd(0x2F);
    delay(200000u);
    lcd_cmd(0x25);
    lcd_cmd(0x81);
    lcd_cmd(0x14);
    lcd_cmd(0xA2);
    lcd_cmd(0xC8);
    lcd_cmd(0xA0);
    lcd_cmd(0x40);
    lcd_cmd(0xB0);
    lcd_cmd(0xA6);
    lcd_cmd(0xAF);
    delay(200000u);
}

static void i2c_delay(void)
{
    delay(20u);
}

static void sda_high(void)
{
    GPIOB_BSRR = I2C_SDA;
}

static void sda_low(void)
{
    GPIOB_BRR = I2C_SDA;
}

static void scl_high(void)
{
    GPIOB_BSRR = I2C_SCL;
}

static void scl_low(void)
{
    GPIOB_BRR = I2C_SCL;
}

static bool sda_read(void)
{
    return (GPIOB_IDR & I2C_SDA) != 0;
}

static void i2c_start(void)
{
    sda_high();
    scl_high();
    i2c_delay();
    sda_low();
    i2c_delay();
    scl_low();
    i2c_delay();
}

static void i2c_stop(void)
{
    sda_low();
    i2c_delay();
    scl_high();
    i2c_delay();
    sda_high();
    i2c_delay();
}

static bool i2c_write_byte(uint8_t value)
{
    for (uint8_t bit = 0; bit < 8; bit++) {
        scl_low();
        if (value & 0x80u) {
            sda_high();
        } else {
            sda_low();
        }
        i2c_delay();
        scl_high();
        i2c_delay();
        value <<= 1;
    }
    scl_low();
    sda_high();
    i2c_delay();
    scl_high();
    i2c_delay();
    bool ack = !sda_read();
    scl_low();
    i2c_delay();
    return ack;
}

static uint8_t i2c_read_byte(bool ack)
{
    uint8_t value = 0;
    sda_high();
    for (uint8_t bit = 0; bit < 8; bit++) {
        scl_low();
        i2c_delay();
        scl_high();
        i2c_delay();
        value = (uint8_t)((value << 1) | (sda_read() ? 1u : 0u));
    }
    scl_low();
    if (ack) {
        sda_low();
    } else {
        sda_high();
    }
    i2c_delay();
    scl_high();
    i2c_delay();
    scl_low();
    i2c_delay();
    return value;
}

static void i2c_bus_init(void)
{
    GPIOB_BSRR = I2C_SCL | I2C_SDA;
    ms_delay(1);
    for (uint8_t i = 0; i < 9; i++) {
        scl_low();
        i2c_delay();
        scl_high();
        i2c_delay();
    }
    i2c_stop();
}

static bool i2c_probe(uint8_t addr7)
{
    i2c_start();
    bool ack = i2c_write_byte((uint8_t)(addr7 << 1));
    i2c_stop();
    return ack;
}

static bool si_write(const uint8_t *buf, uint8_t len)
{
    i2c_start();
    bool ok = i2c_write_byte((uint8_t)((SI_ADDR << 1) | SI_W));
    for (uint8_t i = 0; ok && i < len; i++) {
        ok = i2c_write_byte(buf[i]);
    }
    i2c_stop();
    return ok;
}

static bool si_read(uint8_t *buf, uint8_t len)
{
    i2c_start();
    bool ok = i2c_write_byte((uint8_t)((SI_ADDR << 1) | SI_R));
    for (uint8_t i = 0; ok && i < len; i++) {
        buf[i] = i2c_read_byte(i < (uint8_t)(len - 1u));
    }
    i2c_stop();
    return ok;
}

static bool si_wait_cts(uint32_t timeout_ms)
{
    uint8_t status = 0;
    do {
        if (!si_read(&status, 1)) {
            return false;
        }
        if (status & 0x80u) {
            return true;
        }
        ms_delay(1);
    } while (timeout_ms--);
    return false;
}

struct si_rev {
    uint8_t pn;
    uint8_t fw_major;
    uint8_t fw_minor;
    uint8_t chip_rev;
    bool ok;
};

static bool si_get_rev(struct si_rev *r)
{
    uint8_t cmd = 0x10u;
    uint8_t resp[9];

    r->ok = false;
    if (!si_wait_cts(100u)) {
        return false;
    }
    if (!si_write(&cmd, 1)) {
        return false;
    }
    if (!si_wait_cts(200u)) {
        return false;
    }
    if (!si_read(resp, 9)) {
        return false;
    }
    r->pn = resp[1];
    r->fw_major = resp[2];
    r->fw_minor = resp[3];
    r->chip_rev = resp[8];
    r->ok = (resp[0] & 0x40u) == 0;
    return true;
}

static bool si_power_up(void)
{
    uint8_t cmd[3] = { 0x01u, 0x10u, 0x05u };
    if (!si_write(cmd, 3)) {
        return false;
    }
    return si_wait_cts(1000u);
}

static bool si_set_volume(uint8_t volume)
{
    uint8_t cmd[6] = { 0x12u, 0x00u, 0x40u, 0x00u, 0x00u, volume };
    if (!si_wait_cts(200u)) {
        return false;
    }
    if (!si_write(cmd, 6)) {
        return false;
    }
    return si_wait_cts(200u);
}

static bool si_tune(uint16_t f10k)
{
    uint8_t cmd[6] = { 0x20u, 0x00u, (uint8_t)(f10k >> 8), (uint8_t)f10k,
                       0x00u, 0x00u };
    if (!si_wait_cts(200u)) {
        return false;
    }
    if (!si_write(cmd, 6)) {
        return false;
    }
    return si_wait_cts(300u);
}

static bool si_rsq(uint8_t *rssi, uint8_t *snr)
{
    uint8_t cmd[2] = { 0x23u, 0x00u };
    uint8_t resp[8];

    if (!si_wait_cts(200u)) {
        return false;
    }
    if (!si_write(cmd, 2)) {
        return false;
    }
    if (!si_wait_cts(200u)) {
        return false;
    }
    if (!si_read(resp, 8)) {
        return false;
    }
    *rssi = resp[4];
    *snr = resp[5];
    return true;
}

static void show_scan_result(uint8_t count, const uint8_t *addrs)
{
    lcd_draw_string(2, 0, "NO SI AT 0X11");
    if (count == 0) {
        lcd_draw_string(4, 0, "BUS EMPTY");
        return;
    }
    lcd_draw_string(5, 0, "ACK:");
    for (uint8_t i = 0; i < count && i < 8; i++) {
        lcd_put_hex8(5, (uint8_t)(30u + i * 12u), addrs[i]);
    }
}

int main(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1) | PIN(2) | PIN(5);

    set_mode(&GPIOA_MODER, 4, MODE_OUT);
    set_mode(&GPIOA_MODER, 5, MODE_OUT);
    set_mode(&GPIOA_MODER, 6, MODE_OUT);
    set_mode(&GPIOA_MODER, 12, MODE_OUT);

    set_mode(&GPIOB_MODER, 8, MODE_OUT);
    set_mode(&GPIOB_MODER, 9, MODE_OUT);
    set_mode(&GPIOB_MODER, 11, MODE_OUT);
    set_mode(&GPIOB_MODER, 12, MODE_OUT);
    set_mode(&GPIOB_MODER, 13, MODE_OUT);
    set_mode(&GPIOB_MODER, 14, MODE_OUT);
    set_mode(&GPIOB_MODER, 15, MODE_OUT);
    GPIOB_OTYPER |= I2C_SCL | I2C_SDA;
    GPIOB_PUPDR = (GPIOB_PUPDR & ~((3u << 16) | (3u << 18))) |
                  ((1u << 16) | (1u << 18));

    set_mode(&GPIOF_MODER, 1, MODE_OUT);
    set_mode(&GPIOF_MODER, 5, MODE_OUT);
    set_mode(&GPIOF_MODER, 9, MODE_OUT);

    GPIOF_BRR = SI_RST;
    GPIOF_BSRR = PIN(5) | PIN(9);
    GPIOA_BSRR = PIN(5) | PIN(12);
    GPIOA_BRR = PIN(4) | PIN(6);
    GPIOB_BSRR = LCD_CS | I2C_SCL | I2C_SDA;
    GPIOB_BRR = LCD_CLK | LCD_RS | LCD_DATA;

    lcd_init();
    lcd_fill(0x00);
    lcd_draw_string(0, 40, "SI4732");

    GPIOF_BSRR = SI_RST;
    ms_delay(20);
    i2c_bus_init();

    bool present = i2c_probe(SI_ADDR);
    if (!present) {
        uint8_t addrs[8];
        uint8_t count = 0;
        for (uint8_t a = 0x08; a < 0x78 && count < 8; a++) {
            if (i2c_probe(a)) {
                addrs[count++] = a;
            }
        }
        show_scan_result(count, addrs);
        for (;;) {
            ms_delay(1000u);
        }
    }

    lcd_draw_string(2, 0, "ACK 0X11");
    lcd_draw_string(3, 0, "POWER UP...");

    if (!si_power_up()) {
        lcd_draw_string(3, 0, "POWER UP ERR");
        for (;;) {
            ms_delay(1000u);
        }
    }

    lcd_draw_string(3, 0, "POWER UP OK");
    struct si_rev rev = { 0u, 0u, 0u, 0u, false };
    si_get_rev(&rev);
    if (rev.ok) {
        lcd_draw_string(4, 0, "PN=0X");
        lcd_put_hex8(4, 30, rev.pn);
        lcd_draw_string(4, 48, "FW=");
        lcd_put_dec(4, 66, rev.fw_major, 1);
        lcd_draw_char(4, 72, '.');
        lcd_put_dec(4, 78, rev.fw_minor, 1);

        lcd_draw_string(5, 0, "CH=0X");
        lcd_put_hex8(5, 30, rev.chip_rev);
    } else {
        lcd_draw_string(4, 0, "GET REV ERR");
    }

    si_set_volume(63u);

    lcd_draw_string(5, 60, "FM");
    lcd_draw_string(7, 0, "SCAN");

    uint16_t best_f = 10000u;
    uint8_t best_rssi = 0;
    for (uint16_t f = 8750u; f <= 10800u; f += 50u) {
        lcd_pos(5, 78);
        lcd_put_freq(5, 78, f);
        if (!si_tune(f)) {
            continue;
        }
        uint8_t rssi = 0;
        uint8_t snr = 0;
        if (si_rsq(&rssi, &snr) && rssi > best_rssi) {
            best_rssi = rssi;
            best_f = f;
        }
    }

    lcd_pos(7, 0);
    lcd_draw_string(7, 0, "BEST ");
    lcd_put_freq(7, 30, best_f);
    lcd_draw_string(7, 66, "R");
    lcd_put_dec(7, 72, best_rssi, 3);

    si_tune(best_f);
    GPIOA_BSRR = PIN_AMP;
    lcd_draw_string(3, 0, "AUDIO ON   ");

    lcd_pos(5, 78);
    lcd_put_freq(5, 78, best_f);

    uint8_t rssi = 0;
    uint8_t snr = 0;
    for (;;) {
        if (si_rsq(&rssi, &snr)) {
            lcd_draw_string(6, 0, "RSSI");
            lcd_put_dec(6, 30, rssi, 3);
            lcd_draw_string(6, 60, "SNR");
            lcd_put_dec(6, 84, snr, 3);
        }
        ms_delay(1000u);
    }
}
