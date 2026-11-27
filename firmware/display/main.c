#include <stdint.h>

#define RCC_IOPENR (*(volatile uint32_t *)0x40021034u)

#define GPIOA_MODER (*(volatile uint32_t *)0x50000000u)
#define GPIOA_BSRR  (*(volatile uint32_t *)0x50000018u)
#define GPIOB_MODER (*(volatile uint32_t *)0x50000400u)
#define GPIOB_BSRR  (*(volatile uint32_t *)0x50000418u)
#define GPIOB_BRR   (*(volatile uint32_t *)0x50000428u)
#define GPIOF_MODER (*(volatile uint32_t *)0x50001400u)
#define GPIOF_BSRR  (*(volatile uint32_t *)0x50001418u)

#define PIN(n) (1u << (n))

#define LCD_CS   PIN(12)
#define LCD_CLK  PIN(13)
#define LCD_RS   PIN(14)
#define LCD_DATA PIN(15)
#define LCD_RST  PIN(11)

static void delay(volatile uint32_t count)
{
    while (count--) {
        __asm volatile("nop");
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

static const uint8_t glyph_R[5] = { 0x7E, 0x09, 0x19, 0x29, 0x46 };
static const uint8_t glyph_T[5] = { 0x01, 0x01, 0x7F, 0x01, 0x01 };
static const uint8_t glyph_dash[5] = { 0x08, 0x08, 0x08, 0x08, 0x08 };
static const uint8_t glyph_8[5] = { 0x36, 0x49, 0x49, 0x49, 0x36 };
static const uint8_t glyph_6[5] = { 0x3C, 0x4A, 0x49, 0x49, 0x31 };
static const uint8_t glyph_0[5] = { 0x3E, 0x41, 0x5D, 0x41, 0x3E };

static void lcd_draw_char(uint8_t page, uint8_t col, const uint8_t *glyph)
{
    lcd_pos(page, col);
    for (uint8_t i = 0; i < 5; i++) {
        lcd_data(glyph[i]);
    }
    lcd_data(0x00);
}

static void lcd_draw_text(void)
{
    const uint8_t *text[6] = { glyph_R, glyph_T, glyph_dash, glyph_8, glyph_6, glyph_0 };
    uint8_t col = 46;
    for (uint8_t i = 0; i < 6; i++) {
        lcd_draw_char(4, col, text[i]);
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

int main(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1) | PIN(5);

    GPIOA_MODER = (GPIOA_MODER & ~((3u << 26) | (3u << 28) | (3u << 10))) |
                  ((1u << 26) | (1u << 28) | (1u << 10));
    GPIOB_MODER = (GPIOB_MODER & ~(0x3FFu << 22)) | (0x155u << 22);
    GPIOF_MODER = (GPIOF_MODER & ~(3u << 18)) | (1u << 18);

    GPIOB_BSRR = LCD_CS | LCD_RST;
    GPIOB_BRR = LCD_CLK | LCD_RS | LCD_DATA;
    GPIOF_BSRR = PIN(9);
    GPIOA_BSRR = PIN(5);

    lcd_init();
    lcd_fill(0x00);
    lcd_draw_text();
    GPIOA_BSRR = (PIN(13) | PIN(14)) << 16;

    for (;;) {
        delay(4000000u);
    }
}
