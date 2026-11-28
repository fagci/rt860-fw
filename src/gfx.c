#include "gfx.h"
#include "font_dig14.h"
#include "font_tomthumb.h"
#include "lcd.h"

#include <string.h>

static uint8_t s_fb[GFX_LINES][GFX_WIDTH];
static uint8_t s_lcd[GFX_LINES][GFX_WIDTH];
static uint8_t s_dirty;

static const uint8_t FONT5X7[][5] = {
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
    { 0x00, 0x7F, 0x41, 0x41, 0x00 }, /* [ */
    { 0x02, 0x04, 0x08, 0x10, 0x20 }, /* \ */
    { 0x00, 0x41, 0x41, 0x7F, 0x00 }, /* ] */
    { 0x04, 0x02, 0x01, 0x02, 0x04 }, /* ^ */
    { 0x40, 0x40, 0x40, 0x40, 0x40 }, /* _ */
};

static const uint8_t *glyph_of(char c)
{
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 32);
    }
    if (c < ' ' || c > '_') {
        return FONT5X7[0];
    }
    return FONT5X7[c - ' '];
}

void gfx_pixel(uint8_t x, uint8_t y, uint8_t color)
{
    if (x >= GFX_WIDTH || y >= GFX_HEIGHT) {
        return;
    }
    uint8_t page = (uint8_t)(y >> 3);
    uint8_t mask = (uint8_t)(1u << (y & 7u));
    if (color) {
        s_fb[page][x] |= mask;
    } else {
        s_fb[page][x] &= (uint8_t)~mask;
    }
    s_dirty |= (uint8_t)(1u << page);
}

void gfx_fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t color)
{
    for (uint8_t yy = 0; yy < h; yy++) {
        for (uint8_t xx = 0; xx < w; xx++) {
            gfx_pixel((uint8_t)(x + xx), (uint8_t)(y + yy), color);
        }
    }
}

void gfx_invert_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
    for (uint8_t yy = 0; yy < h; yy++) {
        uint8_t py = (uint8_t)(y + yy);
        if (py >= GFX_HEIGHT) {
            break;
        }
        uint8_t page = (uint8_t)(py >> 3);
        uint8_t mask = (uint8_t)(1u << (py & 7u));
        for (uint8_t xx = 0; xx < w; xx++) {
            uint8_t px = (uint8_t)(x + xx);
            if (px < GFX_WIDTH) {
                s_fb[page][px] ^= mask;
            }
        }
        s_dirty |= (uint8_t)(1u << page);
    }
}

void gfx_hline(uint8_t x, uint8_t y, uint8_t w, uint8_t color)
{
    gfx_fill_rect(x, y, w, 1u, color);
}

static void draw_char(uint8_t x, uint8_t y, char c, uint8_t scale,
                      uint8_t color)
{
    const uint8_t *g = glyph_of(c);
    for (uint8_t i = 0; i < 5; i++) {
        uint8_t bits = g[i];
        for (uint8_t r = 0; r < 7; r++) {
            if (bits & (1u << r)) {
                if (scale == 1u) {
                    gfx_pixel((uint8_t)(x + i), (uint8_t)(y + r), color);
                } else {
                    gfx_fill_rect((uint8_t)(x + i * 2u),
                                  (uint8_t)(y + r * 2u), 2u, 2u, color);
                }
            }
        }
    }
}

static const Dig14Glyph *glyph_big_of(char c)
{
    if (c < (char)DIG14_FIRST || c > (char)DIG14_LAST) {
        return 0;
    }
    return &DIG14_GLYPHS[(uint8_t)c - DIG14_FIRST];
}

static uint8_t big_advance(char c)
{
    const Dig14Glyph *g = glyph_big_of(c);
    if (g) {
        return g->x_advance;
    }
    if (c == '-' || c == '_') {
        return 11u;
    }
    return 12u;
}

/* Крупный символ: dig_14 как в k1-fw. y — верхняя строка цифр,
 * базовая линия на 13 строк ниже (yOffset цифр = -13). */
static void draw_big_char(uint8_t x, uint8_t y, char c)
{
    const Dig14Glyph *g = glyph_big_of(c);

    if (!g) {
        if (c == '_') {
            gfx_fill_rect(x, (uint8_t)(y + 12u), 10u, 2u, 1u);
        } else if (c == '-') {
            gfx_fill_rect(x, (uint8_t)(y + 6u), 10u, 2u, 1u);
        } else {
            draw_char(x, y, c, 2u, 1u);
        }
        return;
    }

    const uint8_t *b = &DIG14_BITMAP[g->bitmap_offset];
    uint8_t bits = 0u;
    uint8_t bit = 0u;
    int16_t base = (int16_t)y + 13;
    for (uint8_t yy = 0; yy < g->height; yy++) {
        for (uint8_t xx = 0; xx < g->width; xx++, bits <<= 1) {
            if (!(bit++ & 7u)) {
                bits = *b++;
            }
            if (bits & 0x80u) {
                gfx_pixel((uint8_t)(x + g->x_offset + xx),
                          (uint8_t)(base + g->y_offset + yy), 1u);
            }
        }
    }
}

static uint8_t text_width(const char *text, uint8_t scale)
{
    uint16_t w = 0u;
    if (scale == 1u) {
        uint8_t n = 0u;
        while (text[n]) {
            n++;
        }
        return (uint8_t)(n * 6u);
    }
    while (*text) {
        w += big_advance(*text++);
    }
    return (uint8_t)w;
}

void gfx_text(uint8_t x, uint8_t y, const char *text)
{
    while (*text) {
        draw_char(x, y, *text++, 1u, 1u);
        x = (uint8_t)(x + 6u);
    }
}

void gfx_text_right(uint8_t x_right, uint8_t y, const char *text)
{
    uint8_t w = text_width(text, 1u);
    gfx_text((uint8_t)(x_right - w), y, text);
}

void gfx_text2(uint8_t x, uint8_t y, const char *text)
{
    while (*text) {
        char c = *text++;
        draw_big_char(x, y, c);
        x = (uint8_t)(x + big_advance(c));
    }
}

void gfx_text2_right(uint8_t x_right, uint8_t y, const char *text)
{
    uint8_t w = text_width(text, 2u);
    gfx_text2((uint8_t)(x_right - w), y, text);
}

static const TomThumbGlyph *glyph3_of(char c)
{
    if (c < (char)TOMTHUMB_FIRST || c > (char)TOMTHUMB_LAST) {
        c = ' ';
    }
    return &TOMTHUMB_GLYPHS[(uint8_t)c - TOMTHUMB_FIRST];
}

static uint8_t text3_width(const char *text)
{
    uint16_t w = 0u;
    while (*text) {
        w += glyph3_of(*text++)->x_advance;
    }
    return (uint8_t)w;
}

static void draw_small(uint8_t x, uint8_t y, const char *text, uint8_t color)
{
    uint8_t base = (uint8_t)(y + 4u);
    while (*text) {
        const TomThumbGlyph *g = glyph3_of(*text++);
        const uint8_t *b = &TOMTHUMB_BITMAP[g->bitmap_offset];
        uint8_t bits = 0u;
        uint8_t bit = 0u;
        for (uint8_t yy = 0; yy < g->height; yy++) {
            for (uint8_t xx = 0; xx < g->width; xx++, bits <<= 1) {
                if (!(bit++ & 7u)) {
                    bits = *b++;
                }
                if (bits & 0x80u) {
                    gfx_pixel((uint8_t)(x + g->x_offset + xx),
                              (uint8_t)(base + g->y_offset + yy), color);
                }
            }
        }
        x = (uint8_t)(x + g->x_advance);
    }
}

void gfx_text_small(uint8_t x, uint8_t y, const char *text)
{
    draw_small(x, y, text, 1u);
}

void gfx_text_small_inv(uint8_t x, uint8_t y, const char *text)
{
    uint8_t w = text3_width(text);
    gfx_fill_rect((uint8_t)(x - 1u), (uint8_t)(y - 1u),
                  (uint8_t)(w + 2u), 7u, 1u);
    draw_small(x, y, text, 0u);
}

void gfx_text_small_right(uint8_t x_right, uint8_t y, const char *text)
{
    uint8_t w = text3_width(text);
    gfx_text_small((uint8_t)(x_right - w), y, text);
}

uint8_t gfx_text_small_width(const char *text)
{
    return text3_width(text);
}

void gfx_text_inv(uint8_t x, uint8_t y, const char *text)
{
    uint8_t w = text_width(text, 1u);
    gfx_fill_rect(x, (uint8_t)(y - 1u), w, 8u, 1u);
    while (*text) {
        draw_char(x, y, *text++, 1u, 0u);
        x = (uint8_t)(x + 6u);
    }
}

void gfx_bar(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t value,
             uint8_t max)
{
    gfx_fill_rect(x, y, w, h, 0u);
    uint8_t filled = 0u;
    if (max && value >= max) {
        filled = w;
    } else if (max) {
        filled = (uint8_t)(((uint16_t)value * w) / max);
    }
    if (filled) {
        gfx_fill_rect(x, y, filled, h, 1u);
    }
}

void gfx_clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
    s_dirty = 0xFFu;
}

/* Забыть содержимое LCD: следующий flush зальёт все страницы, включая
 * пустые (иначе после включения остаётся мусор в ОЗУ дисплея). */
void gfx_invalidate(void)
{
    memset(s_lcd, 0xFF, sizeof(s_lcd));
}

void gfx_flush(void)
{
    for (uint8_t page = 0; page < GFX_LINES; page++) {
        if (s_dirty & (uint8_t)(1u << page)) {
            uint8_t same = 1u;
            for (uint8_t x = 0; x < GFX_WIDTH; x++) {
                if (s_fb[page][x] != s_lcd[page][x]) {
                    same = 0u;
                    break;
                }
            }
            if (!same) {
                lcd_blit_page(page, s_fb[page]);
                memcpy(s_lcd[page], s_fb[page], GFX_WIDTH);
            }
        }
    }
    s_dirty = 0u;
}
