#include <stdint.h>

#define RCC_IOPENR (*(volatile uint32_t *)0x40021034u)

#define GPIOA_MODER (*(volatile uint32_t *)0x50000000u)
#define GPIOA_BSRR  (*(volatile uint32_t *)0x50000018u)
#define GPIOA_BRR   (*(volatile uint32_t *)0x50000028u)
#define GPIOB_MODER (*(volatile uint32_t *)0x50000400u)
#define GPIOB_BSRR  (*(volatile uint32_t *)0x50000418u)
#define GPIOB_BRR   (*(volatile uint32_t *)0x50000428u)
#define GPIOC_MODER (*(volatile uint32_t *)0x50000800u)
#define GPIOC_PUPDR (*(volatile uint32_t *)0x5000080Cu)
#define GPIOC_IDR   (*(volatile uint32_t *)0x50000810u)
#define GPIOC_BSRR  (*(volatile uint32_t *)0x50000818u)
#define GPIOC_BRR   (*(volatile uint32_t *)0x50000828u)
#define GPIOF_MODER (*(volatile uint32_t *)0x50001400u)
#define GPIOF_BSRR  (*(volatile uint32_t *)0x50001418u)
#define GPIOF_BRR   (*(volatile uint32_t *)0x50001428u)

#define PIN(n) (1u << (n))

#define LCD_CS   PIN(12)
#define LCD_CLK  PIN(13)
#define LCD_RS   PIN(14)
#define LCD_DATA PIN(15)
#define LCD_RST  PIN(11)

#define RF_SCK  PIN(13)
#define RF_CS   PIN(14)
#define RF_SDA  PIN(15)

#define PIN_MODE_INPUT  0u
#define PIN_MODE_OUTPUT 1u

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

static const uint8_t glyph_space[5] = { 0x00, 0x00, 0x00, 0x00, 0x00 };
static const uint8_t glyph_dash[5]  = { 0x08, 0x08, 0x08, 0x08, 0x08 };
static const uint8_t glyph_qmark[5] = { 0x02, 0x01, 0x51, 0x09, 0x06 };
static const uint8_t glyph_0[5] = { 0x3E, 0x51, 0x49, 0x45, 0x3E };
static const uint8_t glyph_1[5] = { 0x00, 0x42, 0x7F, 0x40, 0x00 };
static const uint8_t glyph_2[5] = { 0x42, 0x61, 0x51, 0x49, 0x46 };
static const uint8_t glyph_3[5] = { 0x21, 0x41, 0x45, 0x4B, 0x31 };
static const uint8_t glyph_4[5] = { 0x18, 0x14, 0x12, 0x7F, 0x10 };
static const uint8_t glyph_5[5] = { 0x27, 0x45, 0x45, 0x45, 0x39 };
static const uint8_t glyph_6[5] = { 0x3C, 0x4A, 0x49, 0x49, 0x30 };
static const uint8_t glyph_7[5] = { 0x01, 0x71, 0x09, 0x05, 0x03 };
static const uint8_t glyph_8[5] = { 0x36, 0x49, 0x49, 0x49, 0x36 };
static const uint8_t glyph_9[5] = { 0x06, 0x49, 0x49, 0x29, 0x1E };
static const uint8_t glyph_A[5] = { 0x7E, 0x11, 0x11, 0x11, 0x7E };
static const uint8_t glyph_B[5] = { 0x7F, 0x49, 0x49, 0x49, 0x36 };
static const uint8_t glyph_C[5] = { 0x3E, 0x41, 0x41, 0x41, 0x22 };
static const uint8_t glyph_D[5] = { 0x7F, 0x41, 0x41, 0x41, 0x3E };
static const uint8_t glyph_E[5] = { 0x7F, 0x49, 0x49, 0x49, 0x41 };
static const uint8_t glyph_F[5] = { 0x7F, 0x09, 0x09, 0x09, 0x01 };
static const uint8_t glyph_I[5] = { 0x00, 0x41, 0x7F, 0x41, 0x00 };
static const uint8_t glyph_K[5] = { 0x7F, 0x08, 0x14, 0x22, 0x41 };
static const uint8_t glyph_N[5] = { 0x7F, 0x02, 0x04, 0x08, 0x7F };
static const uint8_t glyph_O[5] = { 0x3E, 0x41, 0x41, 0x41, 0x3E };
static const uint8_t glyph_R[5] = { 0x7F, 0x09, 0x19, 0x29, 0x46 };
static const uint8_t glyph_V[5] = { 0x1F, 0x20, 0x40, 0x20, 0x1F };

static const uint8_t *lcd_glyph(char c)
{
    switch (c) {
    case '0': return glyph_0;
    case '1': return glyph_1;
    case '2': return glyph_2;
    case '3': return glyph_3;
    case '4': return glyph_4;
    case '5': return glyph_5;
    case '6': return glyph_6;
    case '7': return glyph_7;
    case '8': return glyph_8;
    case '9': return glyph_9;
    case 'A': return glyph_A;
    case 'B': return glyph_B;
    case 'C': return glyph_C;
    case 'D': return glyph_D;
    case 'E': return glyph_E;
    case 'F': return glyph_F;
    case 'I': return glyph_I;
    case 'K': return glyph_K;
    case 'N': return glyph_N;
    case 'O': return glyph_O;
    case 'R': return glyph_R;
    case 'V': return glyph_V;
    case '-': return glyph_dash;
    case '?': return glyph_qmark;
    default:  return glyph_space;
    }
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

static void lcd_put_hex(uint8_t page, uint8_t col, uint16_t value)
{
    static const char hex[] = "0123456789ABCDEF";
    for (int shift = 12; shift >= 0; shift -= 4) {
        lcd_draw_char(page, col, hex[(value >> shift) & 0x0Fu]);
        col += 6;
    }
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

static void gpio_set_mode(volatile uint32_t *moder, uint8_t pin, uint32_t mode)
{
    uint32_t mask = 3u << (pin * 2u);
    *moder = (*moder & ~mask) | (mode << (pin * 2u));
}

static void rf_delay(void)
{
    delay(20u);
}

static void rf_write_byte(uint8_t value)
{
    for (uint8_t bit = 0; bit < 8; bit++) {
        GPIOC_BRR = RF_SCK;
        if (value & 0x80u) {
            GPIOC_BSRR = RF_SDA;
        } else {
            GPIOC_BRR = RF_SDA;
        }
        rf_delay();
        GPIOC_BSRR = RF_SCK;
        rf_delay();
        value <<= 1;
    }
}

static void rf_write_reg(uint8_t reg, uint16_t value)
{
    GPIOC_BRR = RF_CS;
    GPIOC_BRR = RF_SCK;
    rf_write_byte(reg);
    rf_write_byte((uint8_t)(value >> 8));
    rf_write_byte((uint8_t)value);
    GPIOC_BSRR = RF_CS;
}

static uint16_t rf_read_reg(uint8_t reg)
{
    uint16_t value = 0;

    GPIOC_BRR = RF_CS;
    GPIOC_BRR = RF_SCK;
    rf_write_byte((uint8_t)(0x80u | reg));
    rf_delay();

    gpio_set_mode(&GPIOC_MODER, 15, PIN_MODE_INPUT);
    GPIOC_PUPDR = (GPIOC_PUPDR & ~(3u << 30)) | (1u << 30);

    for (uint8_t bit = 0; bit < 16; bit++) {
        GPIOC_BRR = RF_SCK;
        rf_delay();
        value <<= 1;
        if (GPIOC_IDR & RF_SDA) {
            value |= 1u;
        }
        rf_delay();
        GPIOC_BSRR = RF_SCK;
        rf_delay();
    }

    gpio_set_mode(&GPIOC_MODER, 15, PIN_MODE_OUTPUT);
    GPIOC_PUPDR &= ~(3u << 30);

    GPIOC_BSRR = RF_CS;
    GPIOC_BSRR = RF_SDA;
    GPIOC_BSRR = RF_SCK;
    return value;
}

static void rf_init(void)
{
    gpio_set_mode(&GPIOC_MODER, 13, PIN_MODE_OUTPUT);
    gpio_set_mode(&GPIOC_MODER, 14, PIN_MODE_OUTPUT);
    gpio_set_mode(&GPIOC_MODER, 15, PIN_MODE_OUTPUT);
    GPIOC_BSRR = RF_CS;
    GPIOC_BSRR = RF_SCK;
    GPIOC_BSRR = RF_SDA;

    rf_write_reg(0x00, 0x8000u);
    delay(200000u);
    rf_write_reg(0x00, 0x0000u);
    rf_write_reg(0x37, 0x1F0Fu);
    rf_write_reg(0x13, 0x03BEu);
    rf_write_reg(0x12, 0x037Bu);
    rf_write_reg(0x11, 0x027Bu);
    rf_write_reg(0x10, 0x007Au);
    rf_write_reg(0x14, 0x0019u);
    rf_write_reg(0x49, 0x2A38u);
    rf_write_reg(0x7B, 0x8420u);
    rf_write_reg(0x33, 0x0100u);
    rf_write_reg(0x34, 0x0000u);
    rf_write_reg(0x35, 0x0000u);
    rf_write_reg(0x1E, 0x4C58u);
    rf_write_reg(0x1F, 0xA656u);
    rf_write_reg(0x3E, 0xA037u);
    rf_write_reg(0x7D, 0xE940u);
    rf_write_reg(0x26, 0x13A0u);
    rf_write_reg(0x36, 0x0022u);
    rf_write_reg(0x37, 0x1F0Fu);
    rf_write_reg(0x30, 0x0200u);
    rf_write_reg(0x30, 0xBFF1u);
    rf_write_reg(0x48, 0xB32Au);
    rf_write_reg(0x47, 0x6040u);
}

static void rf_tone_on(uint16_t hz)
{
    uint16_t word = (uint16_t)(((uint32_t)hz * 1032444u + 50000u) / 100000u);
    GPIOA_BSRR = PIN(6);
    rf_write_reg(0x70, 0xC000u);
    rf_write_reg(0x71, word);
    rf_write_reg(0x30, 0xC3FAu);
    rf_write_reg(0x47, 0x6340u);
}

static void rf_tone_off(void)
{
    rf_write_reg(0x70, 0x0000u);
    rf_write_reg(0x47, 0x6040u);
    rf_write_reg(0x30, 0x0000u);
    GPIOA_BRR = PIN(6);
}

int main(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1) | PIN(2) | PIN(5);

    GPIOA_MODER = (GPIOA_MODER & ~((3u << 26) | (3u << 28) | (3u << 10) |
                                   (3u << 8) | (3u << 12) | (3u << 24) |
                                   (3u << 30))) |
                  ((1u << 26) | (1u << 28) | (1u << 10) |
                   (1u << 8) | (1u << 12) | (1u << 24) | (1u << 30));
    GPIOB_MODER = (GPIOB_MODER & ~((0x3FFu << 22) | (0x3Fu << 10))) |
                  ((0x155u << 22) | (0x15u << 10));
    GPIOF_MODER = (GPIOF_MODER & ~((3u << 18) | (3u << 10) | (3u << 2))) |
                  ((1u << 18) | (1u << 10) | (1u << 2));

    GPIOB_BSRR = LCD_CS | LCD_RST | PIN(5) | PIN(6) | PIN(7);
    GPIOB_BRR = LCD_CLK | LCD_RS | LCD_DATA;
    GPIOF_BSRR = PIN(9) | PIN(5);
    GPIOF_BRR = PIN(1);
    GPIOA_BSRR = PIN(5) | PIN(12) | PIN(15);
    GPIOA_BRR = PIN(4);

    lcd_init();
    lcd_fill(0x00);

    rf_init();
    uint16_t id = rf_read_reg(0x00);
    uint16_t rev = rf_read_reg(0x01);

    lcd_draw_string(0, 40, "BK4819");
    if (id == 0x4819u) {
        lcd_draw_string(2, 33, "ID  OK");
    } else {
        lcd_draw_string(2, 33, "ID  ??");
    }
    lcd_put_hex(3, 45, id);
    lcd_draw_string(5, 36, "REV");
    lcd_put_hex(6, 45, rev);

    for (;;) {
        rf_tone_on(1000u);
        ms_delay(500u);
        rf_tone_off();
        ms_delay(1500u);
    }
}
