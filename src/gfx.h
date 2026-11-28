#pragma once

#include <stdint.h>

#define GFX_WIDTH  128
#define GFX_HEIGHT 64
#define GFX_LINES  8

void gfx_clear(void);
void gfx_invalidate(void);
void gfx_flush(void);
void gfx_pixel(uint8_t x, uint8_t y, uint8_t color);
void gfx_fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t color);
void gfx_invert_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h);
void gfx_hline(uint8_t x, uint8_t y, uint8_t w, uint8_t color);
void gfx_text(uint8_t x, uint8_t y, const char *text);
void gfx_text_right(uint8_t x_right, uint8_t y, const char *text);
void gfx_text2(uint8_t x, uint8_t y, const char *text);
void gfx_text2_right(uint8_t x_right, uint8_t y, const char *text);
void gfx_text_small(uint8_t x, uint8_t y, const char *text);
void gfx_text_small_right(uint8_t x_right, uint8_t y, const char *text);
void gfx_text_small_inv(uint8_t x, uint8_t y, const char *text);
uint8_t gfx_text_small_width(const char *text);
void gfx_text_inv(uint8_t x, uint8_t y, const char *text);
void gfx_bar(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t value,
             uint8_t max);
