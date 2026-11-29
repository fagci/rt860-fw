#include "bands.h"
#include "bandapp.h"
#include "battery.h"
#include "bk4819.h"
#include "channels.h"
#include "cmd.h"
#include "fc.h"
#include "gfx.h"
#include "hal.h"
#include "keys.h"
#include "lcd.h"
#include "led.h"
#include "loot.h"
#include "menu.h"
#include "radio.h"
#include "scan.h"
#include "settings.h"
#include "si4732.h"
#include "uart.h"
#include "w25q.h"

#define SCREEN_VFO  0u
#define SCREEN_LOOT 1u
#define SCREEN_CH   2u

#define MHZ_UNITS 100000u

/* Сетка VFO: модуляция/ RX по верхнему краю крупных цифр, шаг и десятки
 * герц — по их базовой линии. */
#define VFO_BLOCK1_Y  10u
#define VFO_BLOCK2_Y  29u
#define VFO_STEP_DY   9u
#define VFO_FREQ_RIGHT 109u

static uint8_t s_screen;
static uint8_t s_loot_sel;
static uint8_t s_loot_top;
static uint8_t s_loot_sort;
static bool s_loot_rev;
static Vfo s_loot_saved;
static uint16_t s_ch_sel;
static uint16_t s_ch_top;
static Vfo s_ch_saved;
static char s_msg[18];
static uint32_t s_msg_until;
static bool s_msg_shown;
static uint8_t s_deferred_digit;

static bool s_edit;
static uint8_t s_edit_target;
static char s_buf[12];
static uint8_t s_len;
static uint8_t s_frac;
static bool s_dot;
static uint32_t s_max_int;

static const uint32_t POW10[] = {1, 10, 100, 1000, 10000, 100000};

static char *put_str(char *p, const char *s)
{
    while (*s) {
        *p++ = *s++;
    }
    return p;
}

static char *put_u32(char *p, uint32_t value, uint8_t min_digits)
{
    char tmp[12];
    uint8_t n = 0u;
    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && n < sizeof(tmp));
    while (n < min_digits) {
        tmp[n++] = '0';
    }
    while (n) {
        *p++ = tmp[--n];
    }
    return p;
}

/* Возраст/длительность в 3 знака: 12S, 34M, 2H. */
static char *put_age(char *p, uint16_t sec)
{
    if (sec < 60u) {
        p = put_u32(p, sec, 1u);
        *p++ = 'S';
    } else if (sec < 6000u) {
        p = put_u32(p, (uint32_t)(sec / 60u), 1u);
        *p++ = 'M';
    } else {
        p = put_u32(p, (uint32_t)(sec / 3600u), 1u);
        *p++ = 'H';
    }
    return p;
}

static int32_t convert_domain(int32_t v, int32_t a, int32_t b, int32_t c,
                              int32_t d)
{
    if (v <= a) {
        return c;
    }
    if (v >= b) {
        return d;
    }
    return c + ((v - a) * (d - c) + (b - a) / 2) / (b - a);
}

static const uint8_t SMETER_TICKS[2][12] = {
    { 121, 115, 109, 103, 97, 91, 85, 79, 73, 63, 53, 43 },  /* VHF, дБм */
    { 141, 135, 129, 123, 117, 111, 105, 99, 93, 83, 73, 63 }, /* UHF */
};

/* S-метр как UI_RSSIBar в k1-fw vfo1.c: полоса по dBm, высота по SNR,
 * насечки и цифра дБм справа. Если измерения недоступны — ничего не рисуем. */
static void draw_smeter(uint8_t y)
{
    gfx_fill_rect(0, y, GFX_WIDTH, 8u, 0u);

    if (radio_tx_active() || vfos[active_vfo].radio != DEV_BK ||
        !radio_rssi_valid()) {
        return;
    }

    const uint8_t *ticks =
        SMETER_TICKS[vfos[active_vfo].f10 >= 3000000u ? 1u : 0u];
    int16_t dbm = radio_rssi_dbm();
    int16_t dmin = (int16_t)-ticks[0];
    int16_t dmax = (int16_t)-ticks[11];

    uint8_t bar_w = 104u;
    uint8_t w = (uint8_t)convert_domain(dbm, dmin, dmax, 0, bar_w);

    uint8_t snr = (uint8_t)convert_domain((int32_t)bk_snr(), 24, 170, 0, 30);
    uint8_t h = (uint8_t)convert_domain(snr, 0, 30, 1, 6);

    char num[8];
    char *p = num;
    if (dbm < 0) {
        *p++ = '-';
        p = put_u32(p, (uint32_t)(-dbm), 2u);
    } else {
        *p++ = '+';
        p = put_u32(p, (uint32_t)dbm, 2u);
    }
    *p = 0;
    if (settings_show_level()) {
        gfx_text_small_right(127u, (uint8_t)(y + 1u), num);
    }

    uint8_t base = (uint8_t)(y + 7u);
    if (w) {
        gfx_fill_rect(0, (uint8_t)(base - h), w, h, 1u);
    }
    gfx_hline(0, base, bar_w, 1u);

    for (uint8_t i = 1u; i <= 12u; i++) {
        int16_t tx = (int16_t)-ticks[i - 1u];
        uint8_t x = (uint8_t)convert_domain(tx, dmin, dmax, 0, bar_w);
        uint8_t th = (i == 9u) ? 4u : 2u;
        gfx_invert_rect(x, (uint8_t)(base - th), 1u, th);
    }
}

/* Точность после точки определяется шагом: 25 кГц -> 3 знака,
   100 кГц -> 1, 1 кГц -> 3; для 50/500 Гц оставляем 5 знаков
   (3 крупных + 2 мелких), чтобы не мельчить. */
static uint8_t step_decimals(uint32_t step)
{
    uint8_t tz = 0u;
    uint8_t dp;

    if (!step) {
        return 3u;
    }
    while ((step % 10u) == 0u) {
        step /= 10u;
        tz++;
    }
    dp = tz >= 5u ? 0u : (uint8_t)(5u - tz);
    if (dp == 4u) {
        dp = 5u;
    }
    return dp;
}

static void fmt_mhz(uint32_t f10, uint32_t step, char *out)
{
    uint8_t dp = step_decimals(step);
    char *p = out;

    p = put_u32(p, f10 / MHZ_UNITS, 1u);
    if (dp) {
        *p++ = '.';
        p = put_u32(p, (f10 % MHZ_UNITS) / POW10[5u - dp], dp);
    }
    *p = 0;
}

/* Крупная частота: 123.456, десятки герц — отдельным мелким шрифтом.
   Количество знаков задаёт шаг. */
static void draw_freq(uint8_t y, uint32_t f10, uint32_t step, bool show_tens)
{
    uint8_t dp = step_decimals(step);
    uint8_t big_dp = dp > 3u ? 3u : dp;
    uint8_t small_dp = dp > 3u ? (uint8_t)(dp - 3u) : 0u;
    uint32_t fp = f10 % MHZ_UNITS;
    char buf[16];
    char *p = buf;

    p = put_u32(p, f10 / MHZ_UNITS, 1u);
    if (big_dp) {
        *p++ = '.';
        p = put_u32(p, fp / POW10[5u - big_dp], big_dp);
    }
    *p = 0;
    gfx_text2_right(VFO_FREQ_RIGHT, y, buf);

    if (small_dp && show_tens) {
        p = buf;
        p = put_u32(p, fp % POW10[small_dp], small_dp);
        *p = 0;
        gfx_text_small_right(127u, (uint8_t)(y + VFO_STEP_DY), buf);
    }
}

static void set_msg(const char *text)
{
    char *p = s_msg;
    while (*text && (p - s_msg) < (int)sizeof(s_msg) - 1) {
        *p++ = *text++;
    }
    *p = 0;
    s_msg_until = millis() + 1500u;
}

static void stop_modes(void)
{
    if (bandapp_active()) {
        bandapp_stop(false);
    }
    if (scan_active()) {
        scan_stop();
    }
    if (fc_active()) {
        fc_stop(false);
    }
}

static const char LOOT_SORT_TAG[LOOT_SORT_COUNT][3] = {
    "TM", "DU", "BL", "FQ"
};

static void loot_tune_sel(void)
{
    if (!loot_count()) {
        return;
    }
    const LootEntry *e = loot_at(s_loot_sel);
    radio_tune(e->f10, false);
    vfos[active_vfo].radio = e->radio;
    vfos[active_vfo].manual = 1u;
    radio_set_mod(e->mod);
    radio_apply();
}

static void loot_exit(bool keep)
{
    if (keep) {
        loot_tune_sel();
    } else {
        vfos[active_vfo] = s_loot_saved;
        radio_apply();
    }
    s_screen = SCREEN_VFO;
}

static void loot_move(int8_t dir)
{
    uint8_t count = loot_count();
    if (!count) {
        return;
    }
    if (dir < 0) {
        s_loot_sel = s_loot_sel ? (uint8_t)(s_loot_sel - 1u)
                                : (uint8_t)(count - 1u);
    } else {
        s_loot_sel = (s_loot_sel + 1u < count) ? (uint8_t)(s_loot_sel + 1u)
                                                : 0u;
    }
    loot_tune_sel();
}

static void loot_set_sort(uint8_t mode)
{
    if (mode >= LOOT_SORT_COUNT) {
        return;
    }
    uint8_t count = loot_count();
    uint32_t keep = count ? loot_at(s_loot_sel)->f10 : 0u;
    if (s_loot_sort == mode) {
        s_loot_rev = !s_loot_rev;
    } else {
        s_loot_sort = mode;
        s_loot_rev = false;
    }
    loot_sort(s_loot_sort, s_loot_rev);
    if (count && keep) {
        for (uint8_t i = 0; i < count; i++) {
            if (loot_at(i)->f10 == keep) {
                s_loot_sel = i;
                break;
            }
        }
    }
    s_loot_top = 0u;
}

static void open_loot(void)
{
    stop_modes();
    s_loot_saved = vfos[active_vfo];
    s_screen = SCREEN_LOOT;
    s_loot_sel = 0u;
    s_loot_top = 0u;
    loot_sort(s_loot_sort, s_loot_rev);
    loot_tune_sel();
}

/* ─── Каналы (стоковый банк W25Q) ────────────────────────────────── */

static void ch_tune_sel(void)
{
    if (chan_count()) {
        chan_apply(s_ch_sel);
    }
}

/* Включить канальный режим VFO на выбранной записи списка. */
static bool vfo_channel_apply(uint16_t index)
{
    uint16_t count = chan_count();

    if (!count) {
        return false;
    }
    if (index >= count) {
        index = 0u;
    }
    if (!chan_apply(index)) {
        return false;
    }
    Vfo *v = &vfos[active_vfo];
    v->chan_mode = 1u;
    v->chan_index = index;
    return true;
}

/* Долгое 3: MR (канал) <-> обычный VFO. */
static void vfo_channel_toggle(void)
{
    Vfo *v = &vfos[active_vfo];

    if (v->chan_mode) {
        v->chan_mode = 0u;
        set_msg("VFO");
        return;
    }
    if (!vfo_channel_apply(v->chan_index)) {
        set_msg("NO CHANNELS");
        return;
    }
    set_msg("MR");
}

static bool vfo_channel_step(int8_t dir)
{
    Vfo *v = &vfos[active_vfo];
    uint16_t count = chan_count();
    uint16_t index = v->chan_index;

    if (!v->chan_mode || !count) {
        return false;
    }
    if (dir < 0) {
        index = index ? (uint16_t)(index - 1u) : (uint16_t)(count - 1u);
    } else {
        index = (index + 1u < count) ? (uint16_t)(index + 1u) : 0u;
    }
    return vfo_channel_apply(index);
}

/* Строка под бейджем VFO: имя канала или CH-NNN стокового слота. */
static const char *vfo_channel_text(const Vfo *v, char *buf)
{
    Channel ch;

    if (!v->chan_mode || !chan_get(v->chan_index, &ch)) {
        return NULL;
    }
    if (ch.name[0]) {
        uint8_t n = 0u;
        while (ch.name[n] && n < 8u) {
            buf[n] = ch.name[n];
            n++;
        }
        buf[n] = 0;
    } else {
        char *p = buf;
        p = put_str(p, "CH-");
        p = put_u32(p, (uint32_t)ch.slot + 1u, 3u);
        *p = 0;
    }
    return buf;
}

static void ch_exit(bool keep)
{
    if (keep) {
        if (!vfo_channel_apply(s_ch_sel)) {
            ch_tune_sel();
        }
    } else {
        vfos[active_vfo] = s_ch_saved;
        radio_apply();
    }
    s_screen = SCREEN_VFO;
}

static void ch_move(int8_t dir)
{
    uint16_t count = chan_count();
    if (!count) {
        return;
    }
    if (dir < 0) {
        s_ch_sel = s_ch_sel ? (uint16_t)(s_ch_sel - 1u)
                            : (uint16_t)(count - 1u);
    } else {
        s_ch_sel = (s_ch_sel + 1u < count) ? (uint16_t)(s_ch_sel + 1u) : 0u;
    }
    ch_tune_sel();
}

static void open_channels(void)
{
    stop_modes();
    if (!chan_count()) {
        set_msg("NO CHANNELS");
        return;
    }
    s_ch_saved = vfos[active_vfo];
    s_screen = SCREEN_CH;
    s_ch_sel = 0u;
    s_ch_top = 0u;
    ch_tune_sel();
}

static void ch_switch_area(int8_t dir)
{
    uint8_t old = chan_area();
    uint8_t next = (uint8_t)((old + (dir < 0 ? CH_AREA_COUNT - 1u : 1u)) %
                             CH_AREA_COUNT);

    if (!chan_area_set(next)) {
        (void)chan_area_set(old);
        set_msg("NO CHANNELS");
        return;
    }
    s_ch_sel = 0u;
    s_ch_top = 0u;
    ch_tune_sel();
    set_msg(chan_area() == CH_AREA_B ? "AREA B" : "AREA A");
}

/* ─── Ввод частоты (стиль NumVal из rt880-fw) ────────────────────── */

#define EDIT_VFO 0u
#define EDIT_SCAN_START 1u
#define EDIT_SCAN_END 2u

static void edit_start(uint8_t target)
{
    s_edit = true;
    s_edit_target = target;
    s_len = 0u;
    s_frac = 0u;
    s_dot = false;
    s_buf[0] = 0;
    s_max_int = 1340u; /* как NumVal в rt880-fw: точка после 1340 МГц */
}

static void edit_abort(void)
{
    s_edit = false;
    if (s_edit_target != EDIT_VFO) {
        s_edit_target = EDIT_VFO;
        scan_edit_cancel();
    }
}

static uint32_t edit_int_part(void)
{
    uint32_t v = 0u;
    for (uint8_t i = 0; i < s_len; i++) {
        if (s_buf[i] == '.') {
            break;
        }
        v = v * 10u + (uint32_t)(s_buf[i] - '0');
    }
    return v;
}

static void edit_add(uint8_t digit)
{
    if (s_len >= sizeof(s_buf) - 1u) {
        return;
    }
    if (s_dot && s_frac >= 5u) {
        return;
    }

    if (!s_dot) {
        if (s_len == 0u && s_max_int == 0u) {
            s_buf[s_len++] = '0';
            s_buf[s_len++] = '.';
            s_dot = true;
            s_frac = 0u;
        } else if (s_len > 0u) {
            uint32_t new_int = edit_int_part() * 10u + digit;
            if (new_int > s_max_int) {
                s_buf[s_len++] = '.';
                s_dot = true;
                s_frac = 0u;
            }
        }
    }
    if (s_len >= sizeof(s_buf) - 1u) {
        return;
    }
    s_buf[s_len++] = (char)('0' + digit);
    s_buf[s_len] = 0;
    if (s_dot) {
        s_frac++;
    }
}

static void edit_dot(void)
{
    if (s_dot || s_len == 0u || s_len >= sizeof(s_buf) - 1u) {
        return;
    }
    s_buf[s_len++] = '.';
    s_buf[s_len] = 0;
    s_dot = true;
    s_frac = 0u;
}

static void edit_backspace(void)
{
    if (!s_len) {
        edit_abort();
        return;
    }
    s_len--;
    if (s_buf[s_len] == '.') {
        s_dot = false;
        s_frac = 0u;
    } else if (s_dot && s_frac > 0u) {
        s_frac--;
    }
    s_buf[s_len] = 0;
    if (!s_len) {
        edit_abort();
    }
}

static uint32_t edit_value(void)
{
    uint32_t int_part = 0u;
    uint32_t frac = 0u;
    uint8_t fd = 0u;
    bool dot = false;

    for (uint8_t i = 0; i < s_len; i++) {
        char c = s_buf[i];
        if (c == '.') {
            dot = true;
        } else if (c >= '0' && c <= '9') {
            if (dot) {
                frac = frac * 10u + (uint32_t)(c - '0');
                fd++;
            } else {
                int_part = int_part * 10u + (uint32_t)(c - '0');
            }
        }
    }
    uint32_t v = int_part * MHZ_UNITS;
    if (fd) {
        if (fd > 5u) {
            fd = 5u;
        }
        v += frac * POW10[5u - fd];
    }
    return v;
}

static void edit_confirm(void)
{
    if (!s_edit) {
        return;
    }
    uint32_t f = edit_value();
    if (f < 15300u || f > 134000000u) {
        set_msg("RANGE");
        return;
    }

    if (s_edit_target == EDIT_VFO) {
        stop_modes();
        radio_entry(f);
        s_edit = false;
        set_msg("TUNED");
        return;
    }

    if (s_edit_target == EDIT_SCAN_START) {
        scan_edit_set_start(f);
        s_edit = false;
        edit_start(EDIT_SCAN_END);
        set_msg("SCAN HI");
        return;
    }

    scan_edit_set_end(f);
    s_edit = false;
    s_edit_target = EDIT_VFO;
    set_msg("SCAN SET");
}

/* ─── Отрисовка ─────────────────────────────────────────────────── */

static void draw_status_line(uint8_t y, const char *text)
{
    gfx_fill_rect(0, y, GFX_WIDTH, 8u, 0u);
    gfx_text(0, y, text);
}

static void draw_vfo_layout(bool editing);
static void draw_status_bar(void);

static void draw_scan_edit(void)
{
    char line[24];
    char buf[16];
    char lo[12];
    char hi[12];
    char *p;

    gfx_clear();
    draw_status_bar();

    p = line;
    p = put_str(p, s_edit_target == EDIT_SCAN_START ? "SCAN LO" : "SCAN HI");
    *p = 0;
    gfx_text_small(0, 10u, line);

    p = buf;
    if (s_len) {
        p = put_str(p, s_buf);
    }
    *p++ = '_';
    *p = 0;
    gfx_text2_right(VFO_FREQ_RIGHT, 18, buf);

    fmt_mhz(scan_range_start(), scan_step(), lo);
    fmt_mhz(scan_range_end(), scan_step(), hi);
    p = line;
    p = put_str(p, lo);
    *p++ = '-';
    p = put_str(p, hi);
    *p = 0;
    gfx_text_small(0, 37, line);
}

static void draw_edit(void)
{
    if (s_edit_target == EDIT_VFO) {
        draw_vfo_layout(true);
    } else {
        draw_scan_edit();
    }
}

/* Батарея в статусной строке: мелкий вольтаж и иконка. */
static void draw_battery_small(uint8_t y)
{
    uint8_t voltage = battery_voltage_01v();
    char buf[8];
    char *p = buf;

    if (battery_valid() && settings_bat_style()) {
        p = put_u32(p, (uint32_t)battery_level() * 100u / 15u, 1u);
        *p++ = '%';
    } else if (battery_valid()) {
        p = put_u32(p, voltage / 10u, 1u);
        *p++ = '.';
        *p++ = (char)('0' + (voltage % 10u));
        *p++ = 'V';
    } else {
        p = put_str(p, "--");
    }
    *p = 0;

    uint8_t tx = (uint8_t)(115u - gfx_text_small_width(buf));
    uint8_t bx = 117u;
    gfx_text_small(tx, y, buf);

    gfx_fill_rect(bx, y, 9u, 1u, 1u);
    gfx_fill_rect(bx, (uint8_t)(y + 6u), 9u, 1u, 1u);
    gfx_fill_rect(bx, y, 1u, 7u, 1u);
    gfx_fill_rect((uint8_t)(bx + 8u), y, 1u, 7u, 1u);
    gfx_fill_rect((uint8_t)(bx + 9u), (uint8_t)(y + 2u), 1u, 3u, 1u);
    gfx_fill_rect((uint8_t)(bx + 1u), (uint8_t)(y + 1u), 7u, 5u, 0u);
    if (battery_valid()) {
        uint8_t w = (uint8_t)((battery_level() * 7u) / 15u);
        if (w) {
            gfx_fill_rect((uint8_t)(bx + 1u), (uint8_t)(y + 1u), w, 5u, 1u);
        }
    }
}

static char *put_step(char *p, uint32_t step);

/* Единая статусная строка: приёмник, антенна, фильтр и батарея. */
static void draw_status_bar(void)
{
    char line[24];
    char *p = line;

    p = put_str(p, radio_device_name());
    *p++ = ' ';
    p = put_str(p, radio_conn_name());
    *p++ = ' ';
    p = put_str(p, radio_ant_name());
    *p = 0;
    gfx_text_small(0, 0, line);
    draw_battery_small(0u);
    gfx_hline(0, 8u, GFX_WIDTH, 1u);
}

static void draw_vfo_block(uint8_t y, Vfo *v, bool active, bool editing,
                           const char *label)
{
    char line[24];
    char name[10];
    char *p;
    const char *chtext = vfo_channel_text(v, name);

    if (active) {
        gfx_text_small_inv(1u, y, label);
        uint8_t tag_x = (uint8_t)(gfx_text_small_width(label) + 3u);
        if (radio_tx_active()) {
            gfx_text_small(tag_x, y, radio_tx_power_low() ? "TX LO" : "TX HI");
        } else if (v->chan_mode) {
            gfx_text_small(tag_x, y, "MR");
        } else if (radio_squelch_open()) {
            gfx_text_small(tag_x, y, "RX");
        }
    }
    /* +2: пустой столбец x=127 и правый просвет шрифта — прижимаем
     * вид модуляции к краю экрана. */
    gfx_text_small_right(128u, y, mod_name(v->mod));

    if (chtext) {
        gfx_text_small(0, (uint8_t)(y + VFO_STEP_DY), chtext);
    } else {
        p = put_step(line, v->step);
        *p = 0;
        gfx_text_small(0, (uint8_t)(y + VFO_STEP_DY), line);
    }

    if (editing) {
        char ibuf[16];
        p = ibuf;
        p = put_str(p, s_buf);
        *p++ = '_';
        *p = 0;
        gfx_text2_right(VFO_FREQ_RIGHT, y, ibuf);
    } else {
        draw_freq(y, v->f10, v->step, true);
    }
}

static void draw_vfo_layout(bool editing)
{
    gfx_clear();
    draw_status_bar();

    /* VFO A всегда сверху, VFO B снизу: зоны не переезжают. */
    draw_vfo_block(VFO_BLOCK1_Y, &vfos[0], active_vfo == 0u,
                   editing && active_vfo == 0u, "A");
    draw_vfo_block(VFO_BLOCK2_Y, &vfos[1], active_vfo == 1u,
                   editing && active_vfo == 1u, "B");

    if (settings_smeter()) {
        draw_smeter(46u);
    }

    if (s_msg[0] && (int32_t)(s_msg_until - millis()) > 0) {
        gfx_text_small(0, 55u, s_msg);
    }
}

static void draw_vfo(void)
{
    draw_vfo_layout(false);
}

static char *put_step(char *p, uint32_t step)
{
    uint32_t khz = step / 100u;
    uint32_t frac = step % 100u;

    p = put_u32(p, khz, 1u);
    if (frac) {
        *p++ = '.';
        *p++ = (char)('0' + frac / 10u);
        if (frac % 10u) {
            *p++ = (char)('0' + frac % 10u);
        }
    }
    *p++ = 'K';
    return p;
}

static void draw_scan(void)
{
    char line[24];
    char lo[12];
    char hi[12];
    char *p;
    const char *state = scan_state() == SCAN_HOLD ? "HOLD" : "RUN";
    uint8_t w;

    gfx_clear();
    draw_status_bar();

    /* Состояние — на месте бейджа VFO, RX — когда скан удержал сигнал. */
    gfx_text_small_inv(1u, VFO_BLOCK1_Y, state);
    if (scan_state() == SCAN_HOLD) {
        gfx_text_small((uint8_t)(gfx_text_small_width(state) + 3u),
                       VFO_BLOCK1_Y, "RX");
    }

    p = put_step(line, scan_step());
    *p = 0;
    gfx_text_small(0, (uint8_t)(VFO_BLOCK1_Y + VFO_STEP_DY), line);
    draw_freq(VFO_BLOCK1_Y, scan_freq(), scan_step(), true);

    /* Границы по краям, скорость — по центру. */
    fmt_mhz(scan_range_start(), scan_step(), lo);
    fmt_mhz(scan_range_end(), scan_step(), hi);
    gfx_text_small(0, 29u, lo);
    gfx_text_small_right(127u, 29u, hi);
    p = line;
    p = put_u32(p, scan_cps(), 1u);
    p = put_str(p, "/s");
    *p = 0;
    w = gfx_text_small_width(line);
    gfx_text_small((uint8_t)(64u - w / 2u), 29u, line);

    uint16_t us = scan_delay_us();
    p = line;
    p = put_u32(p, us / 1000u, 1u);
    if (us % 1000u) {
        *p++ = '.';
        *p++ = (char)('0' + (us % 1000u) / 100u);
    }
    p = put_str(p, "ms");
    *p = 0;
    gfx_text_small(0, 37u, line);

    p = line;
    p = put_str(p, "HIT ");
    p = put_u32(p, loot_count(), 2u);
    *p = 0;
    gfx_text_small_right(127u, 37u, line);

    if (s_msg[0] && (int32_t)(s_msg_until - millis()) > 0) {
        gfx_text_small(0, 45u, s_msg);
    }
}

static uint8_t band_scale_x(uint32_t f, uint32_t start, uint32_t end)
{
    if (f <= start) {
        return 0u;
    }
    if (f >= end) {
        return 127u;
    }
    return (uint8_t)(((uint32_t)(f - start) * 127u) / (end - start));
}

static void draw_band(void)
{
    char line[24];
    char lo[12];
    char hi[12];
    char *p;
    const char *state = bandapp_scanning() ? "RUN" : "HOLD";
    uint8_t w;

    gfx_clear();
    draw_status_bar();

    /* Бейдж и шаг — как в сканере BK (длинное 5). */
    gfx_text_small_inv(1u, VFO_BLOCK1_Y, state);
    if (!bandapp_scanning()) {
        gfx_text_small((uint8_t)(gfx_text_small_width(state) + 3u),
                       VFO_BLOCK1_Y, "RX");
    }

    p = put_step(line, vfos[active_vfo].step);
    *p = 0;
    gfx_text_small(0, (uint8_t)(VFO_BLOCK1_Y + VFO_STEP_DY), line);
    draw_freq(VFO_BLOCK1_Y, bandapp_freq(), vfos[active_vfo].step, true);

    /* Границы полосы по краям, имя полосы — по центру. */
    fmt_mhz(bandapp_start_f(), vfos[active_vfo].step, lo);
    fmt_mhz(bandapp_end_f(), vfos[active_vfo].step, hi);
    gfx_text_small(0, 29u, lo);
    gfx_text_small_right(127u, 29u, hi);
    w = gfx_text_small_width(bandapp_name());
    gfx_text_small((uint8_t)(64u - w / 2u), 29u, bandapp_name());

    /* Слева — прогресс скана (в HOLD — SNR), справа — число находок. */
    p = line;
    if (bandapp_scanning()) {
        p = put_str(p, "SCAN ");
        p = put_u32(p, bandapp_scan_percent(), 1u);
        *p++ = '%';
    } else {
        p = put_str(p, "SNR ");
        p = put_u32(p, bandapp_snr(), 2u);
    }
    *p = 0;
    gfx_text_small(0, 37u, line);

    p = line;
    p = put_str(p, "HIT ");
    p = put_u32(p, bandapp_found(), 2u);
    *p = 0;
    gfx_text_small_right(127u, 37u, line);

    /* Шкала: засечки станций по высоте SNR и стрелка текущей частоты
     * под шкалой остриём вверх (как указатель в rt880-fw). */
    gfx_hline(0, 52u, GFX_WIDTH, 1u);
    for (uint16_t i = 0; i < bandapp_found(); i++) {
        const BandMark *m = bandapp_at(i);
        uint8_t x = band_scale_x(m->f10, bandapp_start_f(),
                                 bandapp_end_f());
        uint8_t lvl = m->snr > 30u ? 30u : m->snr;
        uint8_t h = (uint8_t)(2u + (uint16_t)lvl * 5u / 30u);
        gfx_fill_rect(x, (uint8_t)(52u - h), 1u, h, 1u);
    }
    uint8_t cx = band_scale_x(bandapp_freq(), bandapp_start_f(),
                              bandapp_end_f());
    for (uint8_t k = 0; k < 5u; k++) {
        int16_t x0 = (int16_t)cx - (int16_t)k;
        int16_t x1 = (int16_t)cx + (int16_t)k;
        if (x0 < 0) {
            x0 = 0;
        }
        if (x1 > (int16_t)GFX_WIDTH - 1) {
            x1 = (int16_t)GFX_WIDTH - 1;
        }
        if (x1 >= x0) {
            gfx_fill_rect((uint8_t)x0, (uint8_t)(54u + k),
                          (uint8_t)(x1 - x0 + 1), 1u, 1u);
        }
    }
}

static void draw_fc(void)
{
    char line[24];
    char *p;
    uint32_t f = fc_freq();
    const char *state = fc_state() == FC_HOLD ? "HOLD" : "SCAN";
    uint8_t w;

    gfx_clear();
    draw_status_bar();

    /* Бейдж и шаг — как в сканере BK и BAND. */
    gfx_text_small_inv(1u, VFO_BLOCK1_Y, state);
    if (fc_state() == FC_HOLD) {
        gfx_text_small((uint8_t)(gfx_text_small_width(state) + 3u),
                       VFO_BLOCK1_Y, "RX");
    }

    p = put_step(line, vfos[active_vfo].step);
    *p = 0;
    gfx_text_small(0, (uint8_t)(VFO_BLOCK1_Y + VFO_STEP_DY), line);

    if (f) {
        draw_freq(VFO_BLOCK1_Y, f, vfos[active_vfo].step, true);
    } else {
        gfx_text2_right(VFO_FREQ_RIGHT, VFO_BLOCK1_Y, "---");
    }

    /* RSSI слева, рабочая полоса — по центру, полоса-индикатор ниже. */
    p = line;
    p = put_str(p, "RSSI ");
    p = put_u32(p, fc_rssi(), 3u);
    *p = 0;
    gfx_text_small(0, 29u, line);

    w = gfx_text_small_width(fc_band_name());
    gfx_text_small((uint8_t)(64u - w / 2u), 29u, fc_band_name());

    gfx_fill_rect(0, 37, 128u, 8u, 0u);
    gfx_bar(0, 38, 127u, 6u, fc_rssi(), 255u);
}

static void draw_loot(void)
{
    char line[24];
    char fbuf[12];
    char *p;
    uint8_t count = loot_count();

    gfx_clear();
    draw_status_bar();

    if (s_loot_sel >= count) {
        s_loot_sel = count ? (uint8_t)(count - 1u) : 0u;
    }
    if (s_loot_sel < s_loot_top) {
        s_loot_top = s_loot_sel;
    } else if (s_loot_sel > s_loot_top + 2u) {
        s_loot_top = (uint8_t)(s_loot_sel - 2u);
    }
    if (s_loot_top + 3u > count) {
        s_loot_top = count > 3u ? (uint8_t)(count - 3u) : 0u;
    }

    p = line;
    p = put_str(p, "LOOT ");
    p = put_u32(p, count ? (uint32_t)s_loot_sel + 1u : 0u, 1u);
    *p++ = '/';
    p = put_u32(p, count, 1u);
    *p = 0;
    gfx_text_small(0, 10u, line);

    if (count) {
        const LootEntry *sel = loot_at(s_loot_sel);
        p = line;
        p = put_str(p, LOOT_SORT_TAG[s_loot_sort]);
        if (s_loot_rev) {
            *p++ = '-';
        }
        *p++ = ' ';
        *p++ = 'H';
        p = put_u32(p, sel->hits, 1u);
        *p++ = ' ';
        if (sel->peak) {
            int16_t dbm = (int16_t)sel->peak - 160;
            if (dbm < 0) {
                *p++ = '-';
                p = put_u32(p, (uint32_t)(-dbm), 2u);
            } else {
                *p++ = '+';
                p = put_u32(p, (uint32_t)dbm, 2u);
            }
        } else {
            p = put_str(p, "--");
        }
        *p = 0;
        gfx_text_small_right(127u, 10u, line);
    }

    if (!count) {
        gfx_text_small(0, 18u, "LIST IS EMPTY");
        return;
    }

    const LootEntry *e = loot_at(s_loot_sel);
    draw_freq(18u, e->f10, band_at(e->band)->step, true);

    for (uint8_t row = 0; row < 3u; row++) {
        uint8_t idx = (uint8_t)(s_loot_top + row);
        if (idx >= count) {
            break;
        }
        const LootEntry *it = loot_at(idx);
        uint32_t step = band_at(it->band)->step;
        if (step_decimals(step) > 3u) {
            step = 2500u; /* в строке хватает кГц, точная частота — сверху */
        }
        fmt_mhz(it->f10, step, fbuf);
        p = line;
        *p++ = idx == s_loot_sel ? '>' : ' ';
        *p++ = (it->flags & LOOT_BLACK) ? '-'
                                        : ((it->flags & LOOT_WHITE) ? '+'
                                                                    : ' ');
        *p++ = ' ';
        p = put_str(p, fbuf);
        *p++ = ' ';
        p = put_age(p, loot_age_s(idx));
        *p++ = '/';
        p = put_age(p, it->dur_s);
        *p = 0;
        draw_status_line((uint8_t)(37u + row * 8u), line);
    }
}

static void draw_ch(void)
{
    char line[24];
    char fbuf[12];
    char name[9];
    char *p;
    uint16_t count = chan_count();

    gfx_clear();
    draw_status_bar();

    if (!count) {
        gfx_text_small(0, 18u, "NO CHANNELS");
        return;
    }
    if (s_ch_sel >= count) {
        s_ch_sel = (uint16_t)(count - 1u);
    }
    if (s_ch_sel < s_ch_top) {
        s_ch_top = s_ch_sel;
    } else if (s_ch_sel > s_ch_top + 2u) {
        s_ch_top = (uint16_t)(s_ch_sel - 2u);
    }
    if (s_ch_top + 3u > count) {
        s_ch_top = count > 3u ? (uint16_t)(count - 3u) : 0u;
    }

    p = line;
    p = put_str(p, "CH ");
    p = put_u32(p, (uint32_t)s_ch_sel + 1u, 1u);
    *p++ = '/';
    p = put_u32(p, count, 1u);
    *p++ = ' ';
    p = put_str(p, chan_area_name());
    *p = 0;
    gfx_text_small(0, 10u, line);
    const char *right = chan_zone_name();
    if (s_msg[0] && (int32_t)(s_msg_until - millis()) > 0) {
        right = s_msg;
    }
    gfx_text_small_right(127u, 10u, right);

    Channel sel;
    if (chan_get(s_ch_sel, &sel)) {
        draw_freq(18u, sel.f10, 100u, true);
    }

    for (uint8_t row = 0; row < 3u; row++) {
        uint16_t idx = (uint16_t)(s_ch_top + row);
        Channel ch;
        uint8_t digits = (idx + 1u >= 100u) ? ((idx + 1u >= 1000u) ? 4u : 3u)
                                            : 2u;
        uint8_t name_w = (uint8_t)(8u - (digits - 2u));

        if (idx >= count || !chan_get(idx, &ch)) {
            break;
        }
        if (ch.name[0]) {
            uint8_t n = 0u;
            while (ch.name[n] && n < name_w) {
                name[n] = ch.name[n];
                n++;
            }
            while (n < name_w) {
                name[n++] = ' ';
            }
            name[n] = 0;
        } else {
            p = name;
            p = put_str(p, "CH-");
            p = put_u32(p, (uint32_t)ch.slot + 1u, 3u);
            while ((p - name) < name_w) {
                *p++ = ' ';
            }
            *p = 0;
        }

        p = line;
        *p++ = idx == s_ch_sel ? '>' : ' ';
        *p++ = ' ';
        p = put_u32(p, (uint32_t)idx + 1u, 2u);
        *p++ = ' ';
        p = put_str(p, name);
        *p++ = ' ';
        fmt_mhz(ch.f10, 100u, fbuf);
        p = put_str(p, fbuf);
        *p = 0;
        draw_status_line((uint8_t)(37u + row * 8u), line);
    }
}

static void draw_ui(void)
{
    if (s_edit) {
        draw_edit();
    } else if (s_screen == SCREEN_LOOT) {
        draw_loot();
    } else if (s_screen == SCREEN_CH) {
        draw_ch();
    } else if (bandapp_active()) {
        draw_band();
    } else if (fc_active()) {
        draw_fc();
    } else if (scan_active()) {
        draw_scan();
    } else {
        draw_vfo();
    }
    menu_draw();
    gfx_flush();
}

/* ─── Клавиши ───────────────────────────────────────────────────── */

static void handle_edit_key(const KeyEvent *ev)
{
    uint8_t k = ev->pressed;
    s_deferred_digit = 0u;
    if (k <= 9u) {
        edit_add(k);
        return;
    }

    switch (k) {
    case KEY_PTT:
        edit_confirm();
        return;
    case 17u: /* SIDE1 — backspace */
        edit_backspace();
        return;
    case 10u: /* SIDE2 — clear */
        s_len = 0u;
        s_buf[0] = 0;
        s_dot = false;
        s_frac = 0u;
        return;
    default:
        break;
    }

    if (ev->held == 14u) { /* STAR long — cancel */
        edit_abort();
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
    case 14u: edit_dot(); break;      /* STAR */
    case 15u: edit_backspace(); break; /* HASH */
    case 12u: edit_confirm(); break;   /* MENU */
    case 16u: edit_abort(); break;     /* ALARM */
    default: break;
    }
}

static void handle_loot_key(const KeyEvent *ev)
{
    uint8_t count = loot_count();

    if (ev->held == 0u) { /* длинное 0 — очистить весь список */
        loot_clear();
        s_loot_sel = 0u;
        s_loot_top = 0u;
        return;
    }

    if (count && (ev->pressed == 11u || ev->repeat == 11u)) {
        loot_move(-1);
        return;
    }
    if (count && (ev->pressed == 13u || ev->repeat == 13u)) {
        loot_move(+1);
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
    case 1u: /* 1 — сортировка по времени */
        loot_set_sort(LOOT_SORT_TIME);
        break;
    case 2u: /* 2 — по длительности */
        loot_set_sort(LOOT_SORT_DUR);
        break;
    case 3u: /* 3 — по чёрному/белому списку */
        loot_set_sort(LOOT_SORT_BL);
        break;
    case 4u: /* 4 — по частоте */
        loot_set_sort(LOOT_SORT_F);
        break;
    case 17u: /* SIDE1 — чёрный список */
        if (count) {
            loot_toggle_flag(s_loot_sel, LOOT_BLACK);
        }
        break;
    case 10u: /* SIDE2 — белый список */
        if (count) {
            loot_toggle_flag(s_loot_sel, LOOT_WHITE);
        }
        break;
    case 12u: /* MENU — выбранную в VFO */
    case KEY_PTT:
        if (count) {
            loot_exit(true);
        }
        break;
    case 0u:  /* 0 — удалить выбранную */
    case 14u: /* STAR — удалить выбранную */
        if (count) {
            loot_remove(s_loot_sel);
            count--;
            if (count && s_loot_sel >= count) {
                s_loot_sel = (uint8_t)(count - 1u);
            }
            s_loot_top = 0u;
            loot_tune_sel();
        }
        break;
    case 16u: /* ALARM — выход с восстановлением VFO */
    case 15u: /* HASH */
        loot_exit(false);
        break;
    default:
        break;
    }
}

static void handle_ch_key(const KeyEvent *ev)
{
    uint16_t count = chan_count();

    if (ev->held == 17u || ev->held == 10u) { /* долгие SIDE — Area A/B */
        ch_switch_area(ev->held == 10u ? +1 : -1);
        return;
    }

    if (count && (ev->pressed == 11u || ev->repeat == 11u)) {
        ch_move(-1);
        return;
    }
    if (count && (ev->pressed == 13u || ev->repeat == 13u)) {
        ch_move(+1);
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
    case 12u: /* MENU — канал в VFO */
    case KEY_PTT:
        ch_exit(true);
        break;
    case 15u: /* HASH — выход без изменений */
    case 16u: /* ALARM */
        ch_exit(false);
        break;
    default:
        break;
    }
}

static void handle_scan_key(const KeyEvent *ev)
{
    if (ev->held == 0u) { /* длинное 0 — BAND */
        stop_modes();
        if (!bandapp_start()) {
            set_msg("SI NOT FOUND");
        }
        return;
    }
    if (ev->held == 4u) { /* длинное 4 — FC */
        stop_modes();
        fc_start();
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
    case 5u: /* границы: сначала начало, затем конец */
        scan_begin_edit();
        edit_start(EDIT_SCAN_START);
        break;
    case 1u: /* выдержка + */
        scan_delay_adjust(+1);
        break;
    case 7u: /* выдержка − */
        scan_delay_adjust(-1);
        break;
    case 3u: /* шаг + */
        scan_step_adjust(+1);
        break;
    case 9u: /* шаг − */
        scan_step_adjust(-1);
        break;
    case 17u: /* SIDE1 — в чёрный список и дальше */
        if (scan_state() == SCAN_HOLD) {
            scan_skip_current(LOOT_BLACK);
        }
        break;
    case 10u: /* SIDE2 — в белый список и дальше */
        if (scan_state() == SCAN_HOLD) {
            scan_skip_current(LOOT_WHITE);
        }
        break;
    case 14u: /* STAR — loot */
        open_loot();
        break;
    case 12u: /* MENU — частоту в VFO и выход */
    case KEY_PTT:
        scan_capture();
        break;
    case 15u: /* HASH — выход */
    case 16u: /* ALARM — выход */
        scan_stop();
        break;
    default:
        break;
    }
}

static void handle_band_key(const KeyEvent *ev)
{
    uint8_t k = ev->pressed;

    if (ev->repeat == 11u) {
        if (bandapp_found()) {
            bandapp_station_step(+1);
        } else {
            bandapp_freq_step(+1);
        }
        return;
    }
    if (ev->repeat == 13u) {
        if (bandapp_found()) {
            bandapp_station_step(-1);
        } else {
            bandapp_freq_step(-1);
        }
        return;
    }
    if (k == 11u) {
        if (bandapp_found()) {
            bandapp_station_step(+1);
        } else {
            bandapp_freq_step(+1);
        }
        return;
    }
    if (k == 13u) {
        if (bandapp_found()) {
            bandapp_station_step(-1);
        } else {
            bandapp_freq_step(-1);
        }
        return;
    }

    if (ev->held == 1u) { /* длинное 1 — повторный скан полосы */
        bandapp_rescan();
        return;
    }
    if (ev->held == 4u) { /* длинное 4 — FC */
        stop_modes();
        fc_start();
        return;
    }
    if (ev->held == 5u) { /* длинное 5 — сканер BK */
        stop_modes();
        if (!scan_start()) {
            set_msg("BK ONLY");
        }
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
    case 17u: /* SIDE1 — следующая полоса */
        bandapp_band_step(+1);
        break;
    case 10u: /* SIDE2 — предыдущая полоса */
        bandapp_band_step(-1);
        break;
    case 14u: /* STAR — loot */
        open_loot();
        break;
    case 12u: /* MENU — частоту в VFO и выход */
    case KEY_PTT:
        bandapp_stop(true);
        break;
    case 15u: /* HASH — выход */
    case 16u: /* ALARM — выход */
        bandapp_stop(false);
        break;
    default:
        break;
    }
}

static void handle_vfo_key(const KeyEvent *ev)
{
    uint8_t k = ev->pressed;

    if (ev->repeat == 11u || ev->repeat == 13u) {
        stop_modes();
        int8_t dir = (ev->repeat == 11u) ? +1 : -1;
        if (!vfo_channel_step(dir)) {
            radio_step(dir);
        }
        return;
    }

    if (k <= 9u) {
        /* 0/3/4/5/7/9 с удержанием запускают приложения/меняют режим или
         * мощность: короткое нажатие вводит цифру только после отпускания. */
        if (k == 0u || k == 3u || k == 4u || k == 5u || k == 7u || k == 9u) {
            s_deferred_digit = k;
            return;
        }
        s_deferred_digit = 0u;
        stop_modes();
        vfos[active_vfo].chan_mode = 0u;
        edit_start(EDIT_VFO);
        edit_add(k);
        return;
    }

    if (k == 11u || k == 13u) { /* UP/DOWN */
        stop_modes();
        int8_t dir = (k == 11u) ? +1 : -1;
        if (!vfo_channel_step(dir)) {
            radio_step(dir);
        }
        return;
    }

    if (k == KEY_PTT) {
        if (settings_ptt_lock()) {
            set_msg("PTT LOCK");
        } else if (scan_active()) {
            scan_capture();
        } else if (fc_active()) {
            fc_stop(true);
        } else if (!radio_tx(true)) {
            if (!radio_tx_enabled()) {
                set_msg("TX OFF");
            } else if (radio_busy_tx()) {
                set_msg("BUSY");
            } else {
                set_msg("TX: BK FM ONLY");
            }
        }
        return;
    }

    if (ev->held == 0u) { /* длинное 0: BAND */
        s_deferred_digit = 0u;
        stop_modes();
        if (!bandapp_start()) {
            set_msg("SI NOT FOUND");
        }
        return;
    }

    if (ev->held == 3u) { /* длинное 3: MR (канальный режим) / VFO */
        s_deferred_digit = 0u;
        stop_modes();
        vfo_channel_toggle();
        return;
    }

    if (ev->held == 4u) { /* длинное 4: FC */
        s_deferred_digit = 0u;
        if (fc_active()) {
            fc_stop(false);
        } else {
            stop_modes();
            fc_start();
        }
        return;
    }

    if (ev->held == 5u) { /* длинное 5: сканер BK */
        s_deferred_digit = 0u;
        stop_modes();
        if (!scan_start()) {
            set_msg("BK ONLY");
        }
        return;
    }

    if (ev->held == 7u) { /* длинное 7: список каналов */
        s_deferred_digit = 0u;
        open_channels();
        return;
    }

    if (ev->held == 9u) { /* длинное 9: мощность TX HI/LO */
        s_deferred_digit = 0u;
        radio_tx_power_toggle();
        set_msg(radio_tx_power_low() ? "TX PWR LO" : "TX PWR HI");
        return;
    }

    if (ev->held == 14u) { /* STAR long: следующий VFO */
        if (!fc_active()) {
            radio_select_vfo((uint8_t)(1u - active_vfo));
        }
        return;
    }
    if (ev->held == 15u) { /* HASH long: приёмник */
        stop_modes();
        radio_next_receiver();
        set_msg("RECEIVER");
        return;
    }
    if (ev->held == 17u || ev->held == 10u) { /* SIDE long: тип */
        if (fc_active()) {
            return;
        }
        stop_modes();
        radio_cycle_type(ev->held == 10u ? +1 : -1);
        return;
    }
    if (ev->held == 16u) { /* ALARM long: разъём A/B/AB/OFF/AUTO */
        radio_conn_next();
        set_msg("CONN");
        return;
    }
    if (!ev->released || ev->was_long) {
        return;
    }

    if (s_deferred_digit && ev->released == s_deferred_digit) {
        uint8_t d = s_deferred_digit;
        s_deferred_digit = 0u;
        stop_modes();
        vfos[active_vfo].chan_mode = 0u;
        edit_start(EDIT_VFO);
        edit_add(d);
        return;
    }

    switch (ev->released) {
    case 14u: /* STAR: loot */
        open_loot();
        break;
    case 15u: /* HASH: мод или выход из авторежимов */
        if (fc_active()) {
            fc_stop(false);
        } else if (scan_active()) {
            scan_stop();
        } else {
            radio_mod_adjust(+1);
        }
        break;
    case 12u: /* MENU: остановить авторежим */
        if (fc_active()) {
            fc_stop(false);
        } else if (scan_active()) {
            scan_stop();
        }
        break;
    case 17u: /* SIDE1 — выше диапазон; на BK: шумодав */
        if (fc_active()) {
            fc_band_step(+1);
        } else if (vfos[active_vfo].radio != DEV_SI) {
            radio_squelch_toggle();
            set_msg(radio_squelch_forced() ? "SQ OPEN" : "SQ AUTO");
        } else if (!s_edit) {
            stop_modes();
            radio_next_band(+1);
            set_msg(radio_band()->name);
        }
        break;
    case 10u: /* SIDE2 — ниже диапазон */
        if (fc_active()) {
            fc_band_step(-1);
        } else if (!s_edit) {
            stop_modes();
            radio_next_band(-1);
            set_msg(radio_band()->name);
        }
        break;
    case 16u: /* ALARM */
        if (fc_active()) {
            fc_next_band();
        } else {
            radio_ant_next();
            set_msg("ANT");
        }
        break;
    default:
        break;
    }
}

static void board_pins(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1) | PIN(2) | PIN(5);

    gpio_mode(GPIOB, 11, PIN_MODE_OUTPUT);
    gpio_mode(GPIOB, 12, PIN_MODE_OUTPUT);
    gpio_mode(GPIOB, 13, PIN_MODE_OUTPUT);
    gpio_mode(GPIOB, 14, PIN_MODE_OUTPUT);
    gpio_mode(GPIOB, 15, PIN_MODE_OUTPUT);
    gpio_set(GPIOB, 11);
    gpio_set(GPIOB, 12);
    gpio_clr(GPIOB, 13);
    gpio_clr(GPIOB, 14);
    gpio_clr(GPIOB, 15);

    gpio_mode(GPIOA, 5, PIN_MODE_OUTPUT);
    gpio_set(GPIOA, 5);

    gpio_mode(GPIOA, 4, PIN_MODE_OUTPUT);
    gpio_clr(GPIOA, 4);
    gpio_mode(GPIOA, 6, PIN_MODE_OUTPUT);
    gpio_clr(GPIOA, 6);

    gpio_mode(GPIOF, 9, PIN_MODE_OUTPUT);
    gpio_set(GPIOF, 9);
}

int main(void)
{
    char line[24];
    char *p;

    board_pins();
    led_init();
    hal_init();
    lcd_init();
    gfx_invalidate();
    keys_init();
    uart_init(UART_BAUD_DEFAULT);
    uart_puts("RT860 ALPHA\n");
    w25q_init();
    battery_init();
    chan_init();

    gfx_clear();
    gfx_text(0, 4, "RT-860 ALPHA");
    gfx_text(0, 16, "SI4732 + BK4819");
    gfx_flush();

    si_init();
    bk_init();
    radio_init();

    p = line;
    p = put_str(p, "SI ");
    p = put_str(p, si_present() ? "OK" : "NO");
    p = put_str(p, "   BK ");
    uint16_t id = bk_id();
    p = put_str(p, id == 0x4819u ? "OK" : "NO");
    *p = 0;
    gfx_fill_rect(0, 28, 128u, 8u, 0u);
    gfx_text(0, 28, line);
    gfx_fill_rect(0, 40, 128u, 8u, 0u);
    gfx_text(0, 40, w25q_present() ? "W25Q OK" : "W25Q NO");
    gfx_flush();

    delay_ms(600);
    s_screen = SCREEN_VFO;
    s_loot_sel = 0u;
    s_loot_top = 0u;
    radio_apply();

    uint32_t last_update = millis();
    uint32_t last_draw = 0u;
    uint32_t last_battery = millis();

    for (;;) {
        KeyEvent ev = keys_poll();

        /* Передача: живёт, пока держат PTT; TOT из Radio → TX time.
         * Остальные клавиши на время TX глушим. */
        if (radio_tx_active()) {
            if (keys_current() != KEY_PTT) {
                radio_tx(false);
            } else if (radio_tx_tot()) {
                radio_tx(false);
                set_msg("TOT");
            }
            ev.pressed = KEY_NONE;
            ev.released = KEY_NONE;
            ev.held = KEY_NONE;
            ev.repeat = KEY_NONE;
            last_draw = 0u;
        }
        led_red(radio_tx_active());

        if (cmd_poll()) {
            last_draw = 0u;
        }

        if (ev.pressed != KEY_NONE || ev.held != KEY_NONE ||
            ev.released != KEY_NONE || ev.repeat != KEY_NONE) {
            if (menu_is_open()) {
                menu_key(&ev);
            } else if (ev.held == 12u) { /* долгий MENU — меню на любом экране */
                if (s_screen == SCREEN_CH) {
                    ch_exit(true);
                } else if (!s_edit) {
                    stop_modes();
                }
                menu_open();
            } else if (s_edit) {
                handle_edit_key(&ev);
            } else if (s_screen == SCREEN_LOOT) {
                handle_loot_key(&ev);
            } else if (s_screen == SCREEN_CH) {
                handle_ch_key(&ev);
            } else if (bandapp_active()) {
                handle_band_key(&ev);
            } else if (scan_active()) {
                handle_scan_key(&ev);
            } else {
                handle_vfo_key(&ev);
            }
            last_draw = 0u;
        }

        uint32_t now = millis();

        if ((uint32_t)(now - last_battery) >= 2000u) {
            last_battery = now;
            if (battery_update()) {
                last_draw = 0u;
            }
        }

        if (!menu_is_open()) {
            if (bandapp_active()) {
                bandapp_update();
            } else if (scan_active()) {
                scan_update();
            } else if (fc_active()) {
                fc_update();
            } else if ((uint32_t)(now - last_update) >= 100u) {
                last_update = now;
                radio_update();
            }
        }

        if (last_draw == 0u || (uint32_t)(now - last_draw) >= 150u) {
            bool msg_active = s_msg[0] &&
                              (int32_t)(s_msg_until - now) > 0;
            /* На SI в режиме VFO без сообщения экран не меняется сам:
               не гоняем полную отрисовку каждые 150 мс. Список каналов
               тоже статичен — перерисовываем по клавише и сообщению. */
            bool si_idle = !s_edit && s_screen == SCREEN_VFO &&
                           !scan_active() && !bandapp_active() && !fc_active() &&
                           vfos[active_vfo].radio == DEV_SI;
            bool ch_idle = !s_edit && s_screen == SCREEN_CH;
            bool redraw = last_draw == 0u || (!si_idle && !ch_idle) ||
                          msg_active || s_msg_shown;

            last_draw = now;
            if (redraw) {
                draw_ui();
                s_msg_shown = msg_active;
            }
        }

        delay_ms(5u);
    }
}
