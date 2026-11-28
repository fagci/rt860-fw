#include "hal.h"
#include "si4732.h"
#include "si4735-patches.h"

#define SI_ADDR 0x11u

#define CMD_POWER_UP       0x01u
#define CMD_GET_REV        0x10u
#define CMD_POWER_DOWN     0x11u
#define CMD_SET_PROPERTY   0x12u
#define CMD_FM_TUNE_FREQ   0x20u
#define CMD_FM_RSQ_STATUS  0x23u
#define CMD_AM_TUNE_FREQ   0x40u
#define CMD_AM_RSQ_STATUS  0x43u
#define CMD_FM_AGC_OVERRIDE 0x28u
#define CMD_AM_AGC_OVERRIDE 0x48u

#define STATUS_CTS 0x80u
#define STATUS_ERR 0x40u

#define PROP_SSB_MODE           0x0101u
#define PROP_SSB_BFO            0x0100u
#define PROP_AM_CHANNEL_FILTER  0x3102u
#define PROP_AM_AVC_MAX_GAIN    0x3103u
#define PROP_AM_SOFT_MUTE_MAX   0x3302u
#define PROP_AM_AGC_RELEASE     0x3703u
#define PROP_RX_VOLUME          0x4000u

#define FLG_XOSCEN 0x10u
#define FLG_PATCH  0x20u
#define FUNC_FM    0x00u
#define FUNC_AM    0x01u
#define OUT_ANALOG 0x05u

static bool s_present;
static bool s_on;
static uint8_t s_family; /* 0 none, 1 AM patch, 2 SSB patch, 3 FM */
static uint8_t s_patch_ok;

static void sda_input(void)
{
    uint32_t shift = 9u * 2u;
    GPIOB->MODER &= ~(3u << shift);
    GPIOB->PUPDR = (GPIOB->PUPDR & ~(3u << shift)) | (PIN_PULL_UP << shift);
}

static void sda_output(void)
{
    uint32_t shift = 9u * 2u;
    GPIOB->MODER = (GPIOB->MODER & ~(3u << shift)) |
                   (PIN_MODE_OUTPUT << shift);
}

static void i2c_delay(void)
{
    /* ~3 мкс: ~150 кГц, быстрее прежних 5 мкс с завышенным delay_us.
     * Патч SSB (~10 КБ) льётся по 8 байт, поэтому шина была бутылочным
     * горлом загрузки. */
    delay_cycles(15u);
}

static void sda_high(void) { gpio_set(GPIOB, 9); }
static void sda_low(void) { gpio_clr(GPIOB, 9); }
static void scl_high(void) { gpio_set(GPIOB, 8); }
static void scl_low(void) { gpio_clr(GPIOB, 8); }
static bool sda_read(void) { return gpio_get(GPIOB, 9); }

static void i2c_start(void)
{
    sda_output();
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
    sda_output();
    sda_low();
    i2c_delay();
    scl_high();
    i2c_delay();
    sda_high();
    i2c_delay();
}

static bool i2c_write_byte(uint8_t value)
{
    sda_output();
    for (uint8_t bit = 0; bit < 8; bit++) {
        if (value & 0x80u) {
            sda_high();
        } else {
            sda_low();
        }
        i2c_delay();
        scl_high();
        i2c_delay();
        scl_low();
        i2c_delay();
        value <<= 1;
    }

    sda_input();
    sda_high();
    i2c_delay();
    scl_high();
    i2c_delay();
    uint32_t timeout = 5000u;
    while (sda_read() && --timeout) {
    }
    scl_low();
    i2c_delay();
    return timeout > 0u;
}

static uint8_t i2c_read_byte(bool ack)
{
    sda_input();
    uint8_t value = 0u;

    for (uint8_t bit = 0; bit < 8; bit++) {
        value <<= 1;
        i2c_delay();
        scl_high();
        i2c_delay();
        if (sda_read()) {
            value |= 1u;
        }
        scl_low();
        i2c_delay();
    }

    sda_output();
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

static bool si_write(const uint8_t *buf, uint8_t len)
{
    i2c_start();
    bool ok = i2c_write_byte((uint8_t)(SI_ADDR << 1));
    for (uint8_t i = 0; ok && i < len; i++) {
        ok = i2c_write_byte(buf[i]);
    }
    i2c_stop();
    return ok;
}

static bool si_read(uint8_t *buf, uint8_t len)
{
    i2c_start();
    bool ok = i2c_write_byte((uint8_t)((SI_ADDR << 1) | 1u));
    for (uint8_t i = 0; ok && i < len; i++) {
        buf[i] = i2c_read_byte(i < (uint8_t)(len - 1u));
    }
    i2c_stop();
    return ok;
}

static bool si_wait_cts(uint32_t timeout_ms)
{
    uint8_t status = 0u;
    do {
        if (!si_read(&status, 1)) {
            return false;
        }
        if ((status & STATUS_CTS) && !(status & STATUS_ERR)) {
            return true;
        }
    } while (timeout_ms--);
    return false;
}

static bool si_probe(void)
{
    i2c_start();
    bool ack = i2c_write_byte((uint8_t)(SI_ADDR << 1));
    i2c_stop();
    return ack;
}

static void si_reset_bus(void)
{
    sda_output();
    sda_high();
    i2c_delay();
    for (uint8_t i = 0; i < 9; i++) {
        scl_low();
        i2c_delay();
        scl_high();
        i2c_delay();
    }
    i2c_stop();
}

static void si_set_property(uint16_t prop, uint16_t value)
{
    si_wait_cts(100u);
    uint8_t cmd[6] = {
        CMD_SET_PROPERTY, 0u,
        (uint8_t)(prop >> 8), (uint8_t)prop,
        (uint8_t)(value >> 8), (uint8_t)value,
    };
    si_write(cmd, sizeof(cmd));
    delay_ms(2);
}

static bool si_get_rev(uint8_t rev[9])
{
    uint8_t cmd = CMD_GET_REV;
    if (!si_wait_cts(200u)) {
        return false;
    }
    if (!si_write(&cmd, 1)) {
        return false;
    }
    if (!si_wait_cts(300u)) {
        return false;
    }
    if (!si_read(rev, 9)) {
        return false;
    }
    return !(rev[0] & STATUS_ERR);
}

static void si_power_down(void)
{
    uint8_t cmd = CMD_POWER_DOWN;
    si_wait_cts(100u);
    si_write(&cmd, 1);
    delay_ms(10);
    gpio_clr(GPIOF, 1);
    s_on = false;
    s_family = 0u;
}

static bool si_download_patch(const uint8_t *patch, uint32_t patch_len)
{
    uint32_t i = 0u;
    while (i < patch_len) {
        if (!si_wait_cts(50u)) {
            return false;
        }
        uint8_t row[8];
        row[0] = patch[i];
        for (uint8_t j = 1; j < 8; j++) {
            row[j] = patch[i + j];
        }
        if (!si_write(row, 8)) {
            return false;
        }
        i += 8u;
    }
    return true;
}

static void si_power_up_patch(bool ssb)
{
    gpio_set(GPIOF, 1);
    delay_ms(10);

    uint8_t cmd[3] = { CMD_POWER_UP, FLG_XOSCEN | FLG_PATCH | FUNC_AM,
                       OUT_ANALOG };
    si_write(cmd, sizeof(cmd));
    delay_ms(60);
    s_on = true;

    const uint8_t *patch = ssb ? ssb_patch : am_patch;
    uint32_t len = ssb ? SSB_PATCH_LEN : AM_PATCH_LEN;
    bool ok = si_download_patch(patch, len);

    uint8_t rev[9] = { 0 };
    if (ok && si_get_rev(rev)) {
        ok = (rev[4] == patch[len - 2u]) && (rev[5] == patch[len - 1u]);
    } else {
        ok = false;
    }
    s_patch_ok = ok ? 1u : 0u;

    if (ssb) {
        si_set_property(PROP_SSB_MODE, 0x9012u); /* 3 kHz, AVC on, AFC off */
        si_set_property(PROP_SSB_BFO, 0u);
        si_set_property(PROP_AM_SOFT_MUTE_MAX, 0u);
        si_set_property(PROP_AM_AVC_MAX_GAIN, 0x7800u);
        s_family = 2u;
    } else {
        si_set_property(PROP_AM_SOFT_MUTE_MAX, 0u);
        si_set_property(PROP_AM_CHANNEL_FILTER, 0x0002u);
        si_set_property(PROP_AM_AGC_RELEASE, 20u);
        si_set_property(PROP_AM_AVC_MAX_GAIN, 0x7800u);
        s_family = 1u;
    }
    si_set_property(PROP_RX_VOLUME, 63u);
}

void si_set_agc(bool disable, uint8_t index)
{
    if (!s_on) {
        return;
    }
    uint8_t cmd[3] = {
        (uint8_t)(s_family == 3u ? CMD_FM_AGC_OVERRIDE : CMD_AM_AGC_OVERRIDE),
        (uint8_t)(disable ? 1u : 0u),
        index,
    };
    si_wait_cts(100u);
    si_write(cmd, sizeof(cmd));
}

static bool si_power_up_fm(void)
{
    gpio_set(GPIOF, 1);
    delay_ms(10);

    uint8_t cmd[3] = { CMD_POWER_UP, FLG_XOSCEN | FUNC_FM, OUT_ANALOG };
    if (!si_write(cmd, sizeof(cmd))) {
        return false;
    }
    if (!si_wait_cts(1000u)) {
        return false;
    }
    s_on = true;
    s_family = 3u;
    si_set_property(PROP_RX_VOLUME, 63u);
    return true;
}

void si_init(void)
{
    gpio_mode(GPIOB, 8, PIN_MODE_OUTPUT);
    gpio_mode(GPIOB, 9, PIN_MODE_OUTPUT);
    GPIOB->OTYPER |= PIN(8) | PIN(9);
    gpio_pull(GPIOB, 8, PIN_PULL_UP);
    gpio_pull(GPIOB, 9, PIN_PULL_UP);
    gpio_set(GPIOB, 8);
    gpio_set(GPIOB, 9);

    gpio_mode(GPIOF, 1, PIN_MODE_OUTPUT);
    gpio_clr(GPIOF, 1);

    delay_ms(5);
    gpio_set(GPIOF, 1);
    delay_ms(20);
    si_reset_bus();
    s_present = si_probe();
}

bool si_present(void)
{
    return s_present;
}

bool si_acquire(SiMode mode)
{
    if (!s_present) {
        return false;
    }

    uint8_t want = (mode == SI_MODE_FM) ? 3u
                   : (mode == SI_MODE_LSB || mode == SI_MODE_USB) ? 2u
                                                                  : 1u;
    if (s_on && s_family == want) {
        return true;
    }
    if (s_on) {
        si_power_down();
    }

    if (want == 3u) {
        return si_power_up_fm();
    }
    si_power_up_patch(want == 2u);
    return true;
}

void si_tune(uint32_t f10, SiMode mode)
{
    uint16_t value;
    uint8_t cmd[6] = { 0 };

    if (mode == SI_MODE_FM) {
        value = (uint16_t)(f10 / 1000u); /* 10 kHz units */
        value -= value % 5u;             /* 50 kHz grid */
        cmd[0] = CMD_FM_TUNE_FREQ;
        cmd[1] = 0x01u;
        cmd[2] = (uint8_t)(value >> 8);
        cmd[3] = (uint8_t)value;
        si_wait_cts(200u);
        si_write(cmd, 5);
        si_wait_cts(300u);
        return;
    }

    value = (uint16_t)(f10 / 100u); /* kHz */
    cmd[0] = CMD_AM_TUNE_FREQ;
    if (mode == SI_MODE_USB) {
        cmd[1] = 0x80u;
    } else if (mode == SI_MODE_LSB) {
        cmd[1] = 0x40u;
    } else {
        cmd[1] = 0x01u;
    }
    cmd[2] = (uint8_t)(value >> 8);
    cmd[3] = (uint8_t)value;
    cmd[5] = (uint8_t)(value > 1800u ? 1u : 0u);
    si_wait_cts(200u);
    si_write(cmd, 6);
    si_wait_cts(300u);
}

uint8_t si_rssi(SiMode mode)
{
    bool fm = (mode == SI_MODE_FM);
    uint8_t cmd[2] = { (uint8_t)(fm ? CMD_FM_RSQ_STATUS : CMD_AM_RSQ_STATUS),
                       0u };
    uint8_t resp[8] = { 0 };

    if (!si_wait_cts(100u)) {
        return 0u;
    }
    if (!si_write(cmd, 2)) {
        return 0u;
    }
    if (!si_wait_cts(100u)) {
        return 0u;
    }
    if (!si_read(resp, fm ? 8u : 6u)) {
        return 0u;
    }
    return resp[4];
}

void si_set_volume(uint8_t volume)
{
    if (s_on) {
        si_set_property(PROP_RX_VOLUME, volume > 63u ? 63u : volume);
    }
}

bool si_patch_ok(void)
{
    return s_patch_ok != 0u;
}

const char *si_patch_name(void)
{
    if (s_family == 1u) return "AM";
    if (s_family == 2u) return "SSB";
    if (s_family == 3u) return "FM";
    return "-";
}
