#include "hal.h"
#include "keys.h"

#define ADC_SR    (*(volatile uint32_t *)0x40012400u)
#define ADC_CR1   (*(volatile uint32_t *)0x40012404u)
#define ADC_CR2   (*(volatile uint32_t *)0x40012408u)
#define ADC_SMPR3 (*(volatile uint32_t *)0x40012414u)
#define ADC_SQR1  (*(volatile uint32_t *)0x40012430u)
#define ADC_SQR3  (*(volatile uint32_t *)0x40012438u)
#define ADC_DR    (*(volatile uint32_t *)0x40012450u)

#define LONG_MS 700u
#define REPEAT_START_MS 450u
#define REPEAT_MS 90u

static uint8_t s_stable = KEY_NONE;
static uint8_t s_candidate = KEY_NONE;
static uint8_t s_count;
static uint8_t s_prev = KEY_NONE;
static uint8_t s_adc_stable = 0xFFu;
static uint8_t s_adc_div;
static uint32_t s_press_ms;
static uint8_t s_long_sent;
static uint8_t s_repeat_active;
static uint32_t s_repeat_ms;

static void adc_init(void)
{
    RCC_APBENR2 |= PIN(9);
    delay_ms(1);

    ADC_CR1 = 0u;
    ADC_CR2 = (7u << 17);
    ADC_SMPR3 = 0x3FFFFFFFu;
    ADC_SQR1 = 0u;
    delay_ms(1);

    ADC_CR2 |= PIN(2);
    for (uint32_t i = 0; i < 20000u; i++) {
        if (!(ADC_CR2 & PIN(2))) {
            break;
        }
    }

    ADC_CR2 = (7u << 17) | PIN(0);
    delay_ms(1);
}

static uint16_t adc_read(uint8_t channel)
{
    ADC_SQR1 = 0u;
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

uint16_t keys_adc_read_avg(uint8_t channel)
{
    uint32_t sum = 0;
    for (uint8_t i = 0; i < 8; i++) {
        sum += adc_read(channel);
    }
    return (uint16_t)(sum >> 3);
}

static uint8_t adc_key(uint16_t value, uint8_t current)
{
    const uint16_t t1 = 1990u;
    const uint16_t t2 = 2825u;
    const uint16_t t3 = 3590u;
    const uint16_t h = 64u;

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
    default:
        break;
    }

    if (value < t1) return 17;
    if (value < t2) return 10;
    if (value < t3) return 16;
    return 0xFF;
}

/* В простое все столбцы прижаты к земле: нажатие любой кнопки тянет
   строку вниз, поэтому полный обход матрицы нужен только при реальном
   нажатии. Без нажатий на столбцах нет фронтов — меньше помех в приём. */
static void matrix_idle(void)
{
    gpio_clr(GPIOB, 6);
    gpio_clr(GPIOB, 7);
    gpio_clr(GPIOF, 5);
    gpio_clr(GPIOA, 12);
}

static bool matrix_any_key(void)
{
    matrix_idle();
    delay_cycles(20);

    uint32_t a = GPIOA->IDR;
    uint32_t b = GPIOB->IDR;

    return !(a & PIN(8)) || !(a & PIN(11)) ||
           !(b & PIN(10)) || !(b & PIN(2));
}

static void matrix_drive(uint8_t col)
{
    /* Отпускаем только невыбранные столбцы: выбранный уже low, лишнего
       импульса high->low на нём не будет. */
    if (col != 0u) gpio_set(GPIOA, 12);
    if (col != 1u) gpio_set(GPIOB, 7);
    if (col != 2u) gpio_set(GPIOB, 6);
    if (col != 3u) gpio_set(GPIOF, 5);

    switch (col) {
    case 0: gpio_clr(GPIOA, 12); break;
    case 1: gpio_clr(GPIOB, 7); break;
    case 2: gpio_clr(GPIOB, 6); break;
    default: gpio_clr(GPIOF, 5); break;
    }
}

static uint16_t matrix_scan(void)
{
    uint16_t bits = 0u;

    for (uint8_t col = 0; col < 4; col++) {
        matrix_drive(col);
        delay_cycles(20);

        uint32_t a = GPIOA->IDR;
        uint32_t b = GPIOB->IDR;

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
    return KEY_NONE;
}

void keys_init(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1) | PIN(2) | PIN(5);

    /* Matrix columns: PB7, PB6, PF5, PA12. */
    gpio_mode(GPIOB, 7, PIN_MODE_OUTPUT);
    gpio_mode(GPIOB, 6, PIN_MODE_OUTPUT);
    gpio_mode(GPIOF, 5, PIN_MODE_OUTPUT);
    gpio_mode(GPIOA, 12, PIN_MODE_OUTPUT);
    /* Низкая скорость фронтов на столбцах — меньше гармоник (как keypad
       в k1-fw). */
    gpio_speed(GPIOB, 7, PIN_SPEED_LOW);
    gpio_speed(GPIOB, 6, PIN_SPEED_LOW);
    gpio_speed(GPIOF, 5, PIN_SPEED_LOW);
    gpio_speed(GPIOA, 12, PIN_SPEED_LOW);
    matrix_idle();

    /* Matrix rows: PB10, PA8, PB2, PA11. */
    gpio_mode(GPIOB, 10, PIN_MODE_INPUT);
    gpio_mode(GPIOA, 8, PIN_MODE_INPUT);
    gpio_mode(GPIOB, 2, PIN_MODE_INPUT);
    gpio_mode(GPIOA, 11, PIN_MODE_INPUT);
    gpio_pull(GPIOB, 10, PIN_PULL_UP);
    gpio_pull(GPIOA, 8, PIN_PULL_UP);
    gpio_pull(GPIOB, 2, PIN_PULL_UP);
    gpio_pull(GPIOA, 11, PIN_PULL_UP);

    /* PTT: PA10 active low. */
    gpio_mode(GPIOA, 10, PIN_MODE_INPUT);
    gpio_pull(GPIOA, 10, PIN_PULL_UP);

    /* ADC key ladder: PA0. */
    gpio_mode(GPIOA, 0, PIN_MODE_ANALOG);
    adc_init();
}

KeyEvent keys_poll(void)
{
    KeyEvent ev = { KEY_NONE, KEY_NONE, KEY_NONE, 0u, KEY_NONE };

    uint8_t raw = KEY_NONE;
    if (matrix_any_key()) {
        raw = matrix_code(matrix_scan());
    }
    /* ADC-кнопки опрашиваем реже матрицы: меньше преобразований — меньше
       помех в приём. SIDE/ALARM и так обрабатываются с антидребезгом. */
    if (++s_adc_div >= 4u) {
        s_adc_div = 0u;
        uint16_t a0 = keys_adc_read_avg(0);
        s_adc_stable = adc_key(a0, s_adc_stable);
    }

    if (raw == KEY_NONE) {
        raw = s_adc_stable;
    }
    if (!gpio_get(GPIOA, 10) && raw == KEY_NONE) {
        raw = KEY_PTT;
    }

    if (raw == s_candidate) {
        if (s_count < 3u) {
            s_count++;
        }
    } else {
        s_candidate = raw;
        s_count = 1u;
    }
    if (s_count >= 2u) {
        s_stable = raw;
    }

    if (s_stable != s_prev) {
        if (s_prev != KEY_NONE) {
            ev.released = s_prev;
            ev.was_long = s_long_sent;
        }
        if (s_stable != KEY_NONE) {
            ev.pressed = s_stable;
            s_press_ms = millis();
            s_long_sent = 0u;
            s_repeat_active = 0u;
        }
        s_prev = s_stable;
    }

    if (s_stable != KEY_NONE && !s_long_sent && s_stable != 11u &&
        s_stable != 13u && (uint32_t)(millis() - s_press_ms) >= LONG_MS) {
        ev.held = s_stable;
        s_long_sent = 1u;
    }

    /* UP/DOWN auto-repeat: перестройка удержанием. */
    if ((s_stable == 11u || s_stable == 13u) && !s_long_sent) {
        uint32_t now = millis();
        if (!s_repeat_active) {
            if ((uint32_t)(now - s_press_ms) >= REPEAT_START_MS) {
                s_repeat_active = 1u;
                s_repeat_ms = now;
                ev.repeat = s_stable;
            }
        } else if ((uint32_t)(now - s_repeat_ms) >= REPEAT_MS) {
            s_repeat_ms = now;
            ev.repeat = s_stable;
        }
    }

    return ev;
}

uint8_t keys_current(void)
{
    return s_stable;
}
