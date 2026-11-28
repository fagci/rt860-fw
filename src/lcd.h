#pragma once

#include <stdint.h>

#define LCD_WIDTH 128
#define LCD_HEIGHT 64

void lcd_init(void);
void lcd_blit_page(uint8_t page, const uint8_t *data);
