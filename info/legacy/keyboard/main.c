#include <stdint.h>

#define RCC_IOPENR (*(volatile uint32_t *)0x40021034u)
#define RCC_APBENR2 (*(volatile uint32_t *)0x40021040u)

#define GPIOA_MODER (*(volatile uint32_t *)0x50000000u)
#define GPIOA_PUPDR (*(volatile uint32_t *)0x5000000Cu)
#define GPIOA_IDR   (*(volatile uint32_t *)0x50000010u)
#define GPIOA_BSRR  (*(volatile uint32_t *)0x50000018u)
#define GPIOA_BRR   (*(volatile uint32_t *)0x50000028u)

#define GPIOB_MODER (*(volatile uint32_t *)0x50000400u)
#define GPIOB_PUPDR (*(volatile uint32_t *)0x5000040Cu)
#define GPIOB_IDR   (*(volatile uint32_t *)0x50000410u)
#define GPIOB_BSRR  (*(volatile uint32_t *)0x50000418u)
#define GPIOB_BRR   (*(volatile uint32_t *)0x50000428u)

#define GPIOF_MODER (*(volatile uint32_t *)0x50001400u)
#define GPIOF_PUPDR (*(volatile uint32_t *)0x5000140Cu)
#define GPIOF_IDR   (*(volatile uint32_t *)0x50001410u)
#define GPIOF_BSRR  (*(volatile uint32_t *)0x50001418u)
#define GPIOF_BRR   (*(volatile uint32_t *)0x50001428u)

#define ADC_SR     (*(volatile uint32_t *)0x40012400u)
#define ADC_CR1    (*(volatile uint32_t *)0x40012404u)
#define ADC_CR2    (*(volatile uint32_t *)0x40012408u)
#define ADC_SMPR3  (*(volatile uint32_t *)0x40012414u)
#define ADC_SQR1   (*(volatile uint32_t *)0x40012430u)
#define ADC_SQR3   (*(volatile uint32_t *)0x40012438u)
#define ADC_DR     (*(volatile uint32_t *)0x40012450u)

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

static const uint8_t font_space[5] = { 0x00, 0x00, 0x00, 0x00, 0x00 };
static const uint8_t font_minus[5] = { 0x08, 0x08, 0x08, 0x08, 0x08 };
static const uint8_t font_colon[5] = { 0x00, 0x36, 0x36, 0x00, 0x00 };
static const uint8_t font_star[5]  = { 0x14, 0x08, 0x3E, 0x08, 0x14 };
static const uint8_t font_hash[5]  = { 0x14, 0x7F, 0x14, 0x7F, 0x14 };

static const uint8_t font_digits[10][5] = {
    { 0x3E, 0x51, 0x49, 0x45, 0x3E },
    { 0x00, 0x42, 0x7F, 0x40, 0x00 },
    { 0x42, 0x61, 0x51, 0x49, 0x46 },
    { 0x21, 0x41, 0x45, 0x4B, 0x31 },
    { 0x18, 0x14, 0x12, 0x7F, 0x10 },
    { 0x27, 0x45, 0x45, 0x45, 0x39 },
    { 0x3C, 0x4A, 0x49, 0x49, 0x30 },
    { 0x01, 0x71, 0x09, 0x05, 0x03 },
    { 0x36, 0x49, 0x49, 0x49, 0x36 },
    { 0x06, 0x49, 0x49, 0x29, 0x1E },
};

static const uint8_t font_letters[26][5] = {
    { 0x7E, 0x11, 0x11, 0x11, 0x7E },
    { 0x7F, 0x49, 0x49, 0x49, 0x36 },
    { 0x3E, 0x41, 0x41, 0x41, 0x22 },
    { 0x7F, 0x41, 0x41, 0x22, 0x1C },
    { 0x7F, 0x49, 0x49, 0x49, 0x41 },
    { 0x7F, 0x09, 0x09, 0x09, 0x01 },
    { 0x3E, 0x41, 0x49, 0x49, 0x7A },
    { 0x7F, 0x08, 0x08, 0x08, 0x7F },
    { 0x00, 0x41, 0x7F, 0x41, 0x00 },
    { 0x20, 0x40, 0x41, 0x3F, 0x01 },
    { 0x7F, 0x08, 0x14, 0x22, 0x41 },
    { 0x7F, 0x40, 0x40, 0x40, 0x40 },
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F },
    { 0x7F, 0x04, 0x08, 0x10, 0x7F },
    { 0x3E, 0x41, 0x41, 0x41, 0x3E },
    { 0x7F, 0x09, 0x09, 0x09, 0x06 },
    { 0x3E, 0x41, 0x51, 0x21, 0x5E },
    { 0x7F, 0x09, 0x19, 0x29, 0x46 },
    { 0x46, 0x49, 0x49, 0x49, 0x31 },
    { 0x01, 0x01, 0x7F, 0x01, 0x01 },
    { 0x3F, 0x40, 0x40, 0x40, 0x3F },
    { 0x1F, 0x20, 0x40, 0x20, 0x1F },
    { 0x7F, 0x20, 0x18, 0x20, 0x7F },
    { 0x63, 0x14, 0x08, 0x14, 0x63 },
    { 0x07, 0x08, 0x70, 0x08, 0x07 },
    { 0x61, 0x51, 0x49, 0x45, 0x43 },
};

static const uint8_t *font_glyph(char c)
{
    if (c >= '0' && c <= '9') {
        return font_digits[c - '0'];
    }
    if (c >= 'A' && c <= 'Z') {
        return font_letters[c - 'A'];
    }
    switch (c) {
    case '-': return font_minus;
    case ':': return font_colon;
    case '*': return font_star;
    case '#': return font_hash;
    default:  return font_space;
    }
}

static void lcd_putc(uint8_t page, uint8_t col, char c)
{
    const uint8_t *glyph = font_glyph(c);
    lcd_pos(page, col);
    for (uint8_t i = 0; i < 5; i++) {
        lcd_data(glyph[i]);
    }
    lcd_data(0x00);
}

static void lcd_text(uint8_t page, const char *text)
{
    uint8_t col = 0;
    while (*text != '\0' && col < 128) {
        lcd_putc(page, col, *text++);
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

typedef struct {
    char s[21];
    uint8_t n;
} line_t;

static void line_begin(line_t *l)
{
    l->n = 0;
}

static void line_char(line_t *l, char c)
{
    if (l->n < 20) {
        l->s[l->n++] = c;
    }
}

static void line_str(line_t *l, const char *s)
{
    while (*s != '\0') {
        line_char(l, *s++);
    }
}

static void line_hex(line_t *l, uint16_t value, uint8_t digits)
{
    for (uint8_t i = digits; i > 0; i--) {
        uint8_t nibble = (uint8_t)((value >> ((i - 1) * 4)) & 0x0Fu);
        line_char(l, (char)(nibble < 10 ? '0' + nibble : 'A' + nibble - 10));
    }
}

static void line_dec(line_t *l, uint8_t value)
{
    uint8_t hundreds = 0;
    uint8_t tens = 0;

    while (value >= 100) {
        value -= 100;
        hundreds++;
    }
    while (value >= 10) {
        value -= 10;
        tens++;
    }

    if (hundreds != 0) {
        line_char(l, (char)('0' + hundreds));
        line_char(l, (char)('0' + tens));
    } else if (tens != 0) {
        line_char(l, (char)('0' + tens));
    }
    line_char(l, (char)('0' + value));
}

static void line_flush(const line_t *l, uint8_t page)
{
    char out[21];
    for (uint8_t i = 0; i < 20; i++) {
        out[i] = (i < l->n) ? l->s[i] : ' ';
    }
    out[20] = '\0';
    lcd_text(page, out);
}

static void gpio_config(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1) | PIN(5);

    /* LCD: PB11..PB15 output, PA5 backlight high. */
    GPIOB_MODER = (GPIOB_MODER & ~(0x3FFu << 22)) | (0x155u << 22);
    GPIOA_MODER = (GPIOA_MODER & ~(3u << 10)) | (1u << 10);
    GPIOA_BSRR = PIN(5);

    /* Matrix columns: PB7, PB6, PF5, PA12 - outputs, initially high. */
    GPIOB_MODER = (GPIOB_MODER & ~((3u << 12) | (3u << 14))) |
                  ((1u << 12) | (1u << 14));
    GPIOF_MODER = (GPIOF_MODER & ~(3u << 10)) | (1u << 10);
    GPIOA_MODER = (GPIOA_MODER & ~(3u << 24)) | (1u << 24);
    GPIOB_BSRR = PIN(6) | PIN(7);
    GPIOF_BSRR = PIN(5);
    GPIOA_BSRR = PIN(12);

    /* Matrix rows: PB10, PA8, PB2, PA11 - inputs with pull-up. */
    GPIOB_MODER &= ~((3u << 20) | (3u << 4));
    GPIOA_MODER &= ~((3u << 16) | (3u << 22));
    GPIOB_PUPDR = (GPIOB_PUPDR & ~((3u << 20) | (3u << 4))) |
                  ((1u << 20) | (1u << 4));
    GPIOA_PUPDR = (GPIOA_PUPDR & ~((3u << 16) | (3u << 22))) |
                  ((1u << 16) | (1u << 22));

    /* PTT candidate: PA10 input with pull-up. */
    GPIOA_MODER &= ~(3u << 20);
    GPIOA_PUPDR = (GPIOA_PUPDR & ~(3u << 20)) | (1u << 20);

    /* Spare side inputs: PB0/PB1 pull-up, PF0 pull-down. */
    GPIOB_MODER &= ~((3u << 0) | (3u << 2));
    GPIOB_PUPDR = (GPIOB_PUPDR & ~((3u << 0) | (3u << 2))) |
                  ((1u << 0) | (1u << 2));
    GPIOF_MODER &= ~(3u << 0);
    GPIOF_PUPDR = (GPIOF_PUPDR & ~(3u << 0)) | (2u << 0);

    /* ADC channels: PA0, PA1, PA7 analog. */
    GPIOA_MODER |= (3u << 0) | (3u << 2) | (3u << 14);
}

static void matrix_select(uint8_t col)
{
    GPIOB_BSRR = PIN(6) | PIN(7);
    GPIOF_BSRR = PIN(5);
    GPIOA_BSRR = PIN(12);

    switch (col) {
    case 0: GPIOA_BRR = PIN(12); break;
    case 1: GPIOB_BRR = PIN(7); break;
    case 2: GPIOB_BRR = PIN(6); break;
    default: GPIOF_BRR = PIN(5); break;
    }
}

static uint16_t matrix_scan(void)
{
    uint16_t bits = 0;

    for (uint8_t col = 0; col < 4; col++) {
        matrix_select(col);
        delay(20);

        uint32_t a = GPIOA_IDR;
        uint32_t b = GPIOB_IDR;

        if (!(b & PIN(10))) bits |= (uint16_t)(1u << (col * 4 + 0));
        if (!(a & PIN(8)))  bits |= (uint16_t)(1u << (col * 4 + 1));
        if (!(b & PIN(2)))  bits |= (uint16_t)(1u << (col * 4 + 2));
        if (!(a & PIN(11))) bits |= (uint16_t)(1u << (col * 4 + 3));
    }

    return bits;
}

static uint8_t matrix_code(uint16_t bits)
{
    static const uint8_t map[16] = {
        1, 4, 7, 14,
        2, 5, 8, 0,
        3, 6, 9, 15,
        0xFF, 11, 12, 13,
    };

    for (uint8_t i = 0; i < 16; i++) {
        if (bits & (1u << i)) {
            return map[i];
        }
    }
    return 0xFF;
}

static void adc_init(void)
{
    RCC_APBENR2 |= PIN(9);
    delay(1000);

    ADC_CR1 = 0;
    ADC_CR2 = (7u << 17);
    ADC_SMPR3 = 0x3FFFFFFFu;
    ADC_SQR1 = 0;
    ADC_CR2 = (7u << 17) | PIN(0);
    delay(1000);
}

static uint16_t adc_read(uint8_t channel)
{
    ADC_SQR1 = 0;
    ADC_SQR3 = channel & 0x1Fu;
    (void)ADC_DR;
    ADC_CR2 |= PIN(22) | PIN(20);

    for (uint32_t i = 0; i < 20000u; i++) {
        if (ADC_SR & PIN(1)) {
            break;
        }
    }

    uint16_t value = (uint16_t)(ADC_DR & 0x0FFFu);
    ADC_CR2 &= ~PIN(20);
    return value;
}

static uint16_t adc_read_avg(uint8_t channel)
{
    uint32_t sum = 0;

    for (uint8_t i = 0; i < 8; i++) {
        sum += adc_read(channel);
    }
    return (uint16_t)(sum >> 3);
}

static uint8_t adc_key(uint16_t value, uint8_t current)
{
    const uint16_t t1 = 1990;
    const uint16_t t2 = 2825;
    const uint16_t t3 = 3590;
    const uint16_t h = 64;

    switch (current) {
    case 17:
        if (value < t1 + h) return 17;
        break;
    case 10:
        if (value >= t1 - h && value < t2 + h) return 10;
        break;
    case 16:
        if (value >= t2 - h && value < t3 + h) return 16;
        break;
    case 0xFF:
        if (value >= t3 - h) return 0xFF;
        break;
    }

    if (value < t1) return 17;
    if (value < t2) return 10;
    if (value < t3) return 16;
    return 0xFF;
}

static const char *key_name(uint8_t code)
{
    switch (code) {
    case 0: return "0";
    case 1: return "1";
    case 2: return "2";
    case 3: return "3";
    case 4: return "4";
    case 5: return "5";
    case 6: return "6";
    case 7: return "7";
    case 8: return "8";
    case 9: return "9";
    case 10: return "SIDE2";
    case 11: return "UP";
    case 12: return "MENU";
    case 13: return "DOWN";
    case 14: return "STAR";
    case 15: return "HASH";
    case 16: return "ALARM";
    case 17: return "SIDE1";
    case 18: return "PTT";
    default: return "NONE";
    }
}

int main(void)
{
    gpio_config();
    lcd_init();
    lcd_fill(0x00);
    adc_init();

    uint16_t last_matrix = 0xFFFFu;
    uint8_t adc_stable = 0xFF;
    uint8_t adc_candidate = 0xFF;
    uint8_t adc_count = 0;

    for (;;) {
        uint16_t matrix = matrix_scan();
        uint8_t mcode = matrix_code(matrix);

        uint16_t a0 = adc_read_avg(0);
        uint16_t a1 = adc_read(1);
        uint16_t a7 = adc_read(7);

        uint8_t raw_key = adc_key(a0, adc_stable);
        if (raw_key == adc_candidate) {
            if (adc_count < 3) {
                adc_count++;
            }
        } else {
            adc_candidate = raw_key;
            adc_count = 1;
        }
        if (adc_count >= 2) {
            adc_stable = raw_key;
        }

        uint8_t code = mcode;
        if (code == 0xFF) {
            code = adc_stable;
        }

        uint8_t ptt = (GPIOA_IDR & PIN(10)) ? 0 : 1;
        uint8_t b0 = (GPIOB_IDR & PIN(0)) ? 0 : 1;
        uint8_t b1 = (GPIOB_IDR & PIN(1)) ? 0 : 1;
        uint8_t f0 = (GPIOF_IDR & PIN(0)) ? 1 : 0;
        if (ptt && code == 0xFF) {
            code = 18;
        }

        line_t line;

        line_begin(&line);
        line_str(&line, "KEY:");
        line_str(&line, key_name(code));
        line_flush(&line, 0);

        line_begin(&line);
        line_str(&line, "MAT:");
        line_hex(&line, matrix, 4);
        line_str(&line, " C:");
        line_hex(&line, mcode, 2);
        line_flush(&line, 1);

        line_begin(&line);
        line_str(&line, "A0:");
        line_hex(&line, a0, 4);
        line_str(&line, " A1:");
        line_hex(&line, a1, 4);
        line_flush(&line, 2);

        line_begin(&line);
        line_str(&line, "A7:");
        line_hex(&line, a7, 4);
        line_str(&line, " K:");
        line_hex(&line, adc_stable, 2);
        line_flush(&line, 3);

        line_begin(&line);
        line_str(&line, "P:");
        line_dec(&line, ptt);
        line_str(&line, " B0:");
        line_dec(&line, b0);
        line_str(&line, " B1:");
        line_dec(&line, b1);
        line_str(&line, " F0:");
        line_dec(&line, f0);
        line_flush(&line, 4);

        line_begin(&line);
        line_str(&line, "MAT BIT:");
        for (uint8_t i = 0; i < 16; i++) {
            if (matrix & (1u << i)) {
                line_dec(&line, i);
                break;
            }
        }
        line_flush(&line, 5);

        last_matrix = matrix;
        (void)last_matrix;
        delay(300000u);
    }
}
