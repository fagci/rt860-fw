#include "hal.h"
#include "lcd.h"

static void lcd_cmd(uint8_t value)
{
    gpio_clr(GPIOB, 14);
    gpio_clr(GPIOB, 12);
    for (uint8_t bit = 0; bit < 8; bit++) {
        gpio_clr(GPIOB, 13);
        if (value & 0x80u) {
            gpio_set(GPIOB, 15);
        } else {
            gpio_clr(GPIOB, 15);
        }
        delay_cycles(8);
        gpio_set(GPIOB, 13);
        delay_cycles(8);
        value <<= 1;
    }
    gpio_set(GPIOB, 12);
}

static void lcd_data(uint8_t value)
{
    gpio_set(GPIOB, 14);
    gpio_clr(GPIOB, 12);
    for (uint8_t bit = 0; bit < 8; bit++) {
        gpio_clr(GPIOB, 13);
        if (value & 1u) {
            gpio_set(GPIOB, 15);
        } else {
            gpio_clr(GPIOB, 15);
        }
        delay_cycles(8);
        gpio_set(GPIOB, 13);
        delay_cycles(8);
        value >>= 1;
    }
    gpio_set(GPIOB, 12);
}

static void lcd_set_pos(uint8_t page, uint8_t col)
{
    lcd_cmd((uint8_t)(0xB7u - page));
    lcd_cmd((uint8_t)(0x10u | (col >> 4)));
    lcd_cmd((uint8_t)(col & 0x0Fu));
}

void lcd_init(void)
{
    gpio_clr(GPIOB, 11);
    delay_ms(20);
    gpio_set(GPIOB, 11);
    delay_ms(20);

    lcd_cmd(0xE2);
    delay_ms(2);
    lcd_cmd(0x2C);
    delay_ms(2);
    lcd_cmd(0x2E);
    delay_ms(2);
    lcd_cmd(0x2F);
    delay_ms(2);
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
    delay_ms(2);
}

void lcd_blit_page(uint8_t page, const uint8_t *data)
{
    lcd_set_pos(page, 0);
    for (uint8_t col = 0; col < LCD_WIDTH; col++) {
        lcd_data(data[col]);
    }
}
