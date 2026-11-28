#include "bands.h"
#include "bandapp.h"
#include "bk4819.h"
#include "cmd.h"
#include "fc.h"
#include "gfx.h"
#include "hal.h"
#include "keys.h"
#include "lcd.h"
#include "loot.h"
#include "radio.h"
#include "scan.h"
#include "si4732.h"
#include "uart.h"
#include "w25q.h"

#define SCREEN_VFO  0u
#define SCREEN_LOOT 1u

#define MHZ_UNITS 100000u

static uint8_t s_screen;
static uint8_t s_loot_sel;
static uint8_t s_loot_top;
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

static char *put_signed(char *p, int16_t value, uint8_t min_digits)
{
    if (value < 0) {
        *p++ = '-';
        value = (int16_t)-value;
    } else {
        *p++ = '+';
    }
    return put_u32(p, (uint32_t)value, min_digits);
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
 * насечки и цифра дБм справа. */
static void draw_smeter(uint8_t y)
{
    gfx_fill_rect(0, y, GFX_WIDTH, 8u, 0u);

    if (vfos[active_vfo].radio != DEV_BK || !radio_rssi_valid()) {
        gfx_text(0, y, "RSSI");
        gfx_text_right(127u, y, "--");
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
    gfx_text_right(127u, y, num);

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

/* Все частоты показываем в МГц с 5 знаками — как в rt880-fw. */
static void fmt_mhz(uint32_t f10, char *out)
{
    char *p = out;
    p = put_u32(p, f10 / MHZ_UNITS, 1u);
    *p++ = '.';
    p = put_u32(p, f10 % MHZ_UNITS, 5u);
    *p = 0;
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

static void open_loot(void)
{
    stop_modes();
    s_screen = SCREEN_LOOT;
    s_loot_sel = 0u;
    s_loot_top = 0u;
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

static void draw_edit(void)
{
    char line[24];
    char *p;

    gfx_clear();
    p = line;
    if (s_edit_target == EDIT_SCAN_START) {
        p = put_str(p, "SCAN LO MHz");
    } else if (s_edit_target == EDIT_SCAN_END) {
        p = put_str(p, "SCAN HI MHz");
    } else {
        p = put_str(p, "ENTRY MHz  ");
        p = put_str(p, band_at(vfos[active_vfo].band)->name);
    }
    *p = 0;
    draw_status_line(0, line);

    char buf[16];
    if (s_len) {
        p = buf;
        p = put_str(p, s_buf);
        *p++ = '_';
        *p = 0;
    } else {
        buf[0] = '_';
        buf[1] = 0;
    }
    gfx_text2_right(127, 10, buf);

    draw_status_line(26, "* : DOT   # : BACK");
    draw_status_line(34, "MENU/PTT : OK");
    draw_status_line(42, "* LONG : CANCEL");

    char lim[24];
    char lo[12];
    char hi[12];
    if (s_edit_target == EDIT_VFO) {
        const Band *b = band_at(vfos[active_vfo].band);
        fmt_mhz(b->start, lo);
        fmt_mhz(b->end, hi);
    } else {
        fmt_mhz(scan_range_start(), lo);
        fmt_mhz(scan_range_end(), hi);
    }
    p = lim;
    p = put_str(p, lo);
    *p++ = '-';
    p = put_str(p, hi);
    *p = 0;
    draw_status_line(50, lim);
    draw_status_line(58, "SIDE1:BACK SIDE2:CLR");
}

static void draw_vfo(void)
{
    Vfo *v = &vfos[active_vfo];
    const Band *b = band_at(v->band);
    char line[24];
    char fbuf[12];
    char *p;

    gfx_clear();

    p = line;
    p = put_str(p, active_vfo == 0u ? "A " : "B ");
    p = put_str(p, b->name);
    *p++ = ' ';
    p = put_str(p, mod_name(v->mod));
    *p++ = ' ';
    p = put_str(p, radio_device_name());
    *p++ = radio_manual_receiver() ? 'M' : 'A';
    *p = 0;
    draw_status_line(0, line);

    fmt_mhz(v->f10, fbuf);
    gfx_text2_right(127, 10, fbuf);

    Vfo *o = &vfos[1u - active_vfo];
    char obuf[12];
    fmt_mhz(o->f10, obuf);
    p = line;
    p = put_str(p, active_vfo == 0u ? "B " : "A ");
    p = put_str(p, obuf);
    *p++ = ' ';
    p = put_str(p, band_at(o->band)->name);
    *p = 0;
    draw_status_line(26, line);

    draw_smeter(34u);

    p = line;
    p = put_str(p, "ANT:");
    p = put_str(p, radio_conn_name());
    *p++ = '/';
    p = put_str(p, radio_ant_name());
    *p = 0;
    draw_status_line(42, line);

    if (s_msg[0] && (int32_t)(s_msg_until - millis()) > 0) {
        draw_status_line(50, s_msg);
    } else {
        p = line;
        p = put_str(p, "TYPE:");
        p = put_str(p, band_type_name(b->type));
        p = put_str(p, "  STEP:");
        p = put_u32(p, v->step / 100u, 1u);
        *p++ = 'K';
        *p = 0;
        draw_status_line(50, line);
    }

    draw_status_line(58, "*:LOOT 4L:FC 5L:SCAN");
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
    char fbuf[12];
    char *p;

    gfx_clear();

    p = line;
    p = put_str(p, scan_state() == SCAN_HOLD ? "SCAN HOLD " : "SCAN RUN  ");
    p = put_step(p, scan_step());
    *p++ = ' ';
    p = put_u32(p, scan_cps(), 1u);
    p = put_str(p, "/s");
    *p = 0;
    draw_status_line(0, line);

    fmt_mhz(scan_freq(), fbuf);
    gfx_text2_right(127, 10, fbuf);

    char lo[12];
    char hi[12];
    fmt_mhz(scan_range_start(), lo);
    fmt_mhz(scan_range_end(), hi);
    p = line;
    p = put_str(p, lo);
    *p++ = '-';
    p = put_str(p, hi);
    *p = 0;
    draw_status_line(26, line);

    p = line;
    p = put_str(p, "HIT ");
    p = put_u32(p, loot_count(), 2u);
    p = put_str(p, " R");
    p = put_signed(p, radio_rssi_dbm(), 1u);
    p = put_str(p, " P");
    p = put_signed(p, scan_peak_dbm(), 1u);
    *p = 0;
    draw_status_line(34, line);

    p = line;
    p = put_str(p, "F");
    p = put_signed(p, scan_floor_dbm(), 1u);
    p = put_str(p, " T");
    p = put_signed(p, scan_thr_dbm(), 1u);
    p = put_str(p, " DL");
    p = put_u32(p, scan_delay_us(), 1u);
    *p = 0;
    draw_status_line(42, line);

    if (s_msg[0] && (int32_t)(s_msg_until - millis()) > 0) {
        draw_status_line(50, s_msg);
    } else {
        draw_status_line(50, "S1:BLK S2:WHT *:LOOT");
    }
    p = line;
    p = put_str(p, "ANT:");
    p = put_str(p, radio_conn_name());
    *p++ = '/';
    p = put_str(p, radio_ant_name());
    *p = 0;
    draw_status_line(58, line);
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
    char fbuf[12];
    char *p;

    gfx_clear();

    p = line;
    p = put_str(p, "BAND ");
    p = put_str(p, bandapp_name());
    *p++ = ' ';
    if (bandapp_scanning()) {
        p = put_str(p, "SCAN");
    } else {
        p = put_str(p, "HIT ");
        p = put_u32(p, bandapp_found(), 2u);
    }
    *p = 0;
    draw_status_line(0, line);

    fmt_mhz(bandapp_freq(), fbuf);
    gfx_text2_right(127, 10, fbuf);

    p = line;
    if (bandapp_scanning()) {
        p = put_str(p, "SCAN ");
        p = put_u32(p, bandapp_scan_percent(), 1u);
        *p++ = '%';
        p = put_str(p, "  HIT ");
        p = put_u32(p, bandapp_found(), 2u);
    } else {
        p = put_str(p, "SNR ");
        p = put_u32(p, bandapp_snr(), 2u);
        p = put_str(p, "  RSSI ");
        p = put_u32(p, bandapp_rssi(), 3u);
    }
    *p = 0;
    draw_status_line(26, line);

    char lo[12];
    char hi[12];
    fmt_mhz(bandapp_start_f(), lo);
    fmt_mhz(bandapp_end_f(), hi);
    p = line;
    p = put_str(p, lo);
    *p++ = '-';
    p = put_str(p, hi);
    *p = 0;
    draw_status_line(34, line);

    /* Шкала: засечки найденных станций по высоте SNR и курсор частоты. */
    gfx_hline(0, 49u, GFX_WIDTH, 1u);
    for (uint16_t i = 0; i < bandapp_found(); i++) {
        const BandMark *m = bandapp_at(i);
        uint8_t x = band_scale_x(m->f10, bandapp_start_f(),
                                 bandapp_end_f());
        uint8_t lvl = m->snr > 30u ? 30u : m->snr;
        uint8_t h = (uint8_t)(2u + (uint16_t)lvl * 5u / 30u);
        gfx_fill_rect(x, (uint8_t)(49u - h), 1u, h, 1u);
    }
    uint8_t cx = band_scale_x(bandapp_freq(), bandapp_start_f(),
                              bandapp_end_f());
    gfx_invert_rect(cx, 42u, 1u, 8u);

    draw_status_line(50, "1L:SCAN SIDE:BAND");
    draw_status_line(58, "*:LOOT MENU:VFO");
}

static void draw_fc(void)
{
    char line[24];
    char fbuf[12];
    char *p;
    uint32_t f = fc_freq();

    gfx_clear();
    p = line;
    p = put_str(p, "FC ");
    p = put_str(p, fc_band_name());
    p = put_str(p, fc_state() == FC_HOLD ? " HOLD" : " SCAN");
    *p = 0;
    draw_status_line(0, line);

    if (f) {
        fmt_mhz(f, fbuf);
    } else {
        fbuf[0] = '-';
        fbuf[1] = '-';
        fbuf[2] = '-';
        fbuf[3] = 0;
    }
    gfx_text2_right(127, 10, fbuf);

    p = line;
    p = put_str(p, "RSSI ");
    p = put_u32(p, fc_rssi(), 3u);
    *p = 0;
    draw_status_line(26, line);

    gfx_fill_rect(0, 34, 128u, 8u, 0u);
    gfx_bar(0, 35, 127u, 6u, fc_rssi(), 255u);

    draw_status_line(42, "ALM:BAND  PTT:VFO");
    draw_status_line(50, "HASH:EXIT");
    draw_status_line(58, "MENU-LONG:LOOT");
}

static void draw_loot(void)
{
    char line[24];
    char fbuf[12];
    char *p;
    uint8_t count = loot_count();

    gfx_clear();
    p = line;
    p = put_str(p, "LOOT ");
    p = put_u32(p, count, 2u);
    p = put_str(p, "/32  MENU:TUNE");
    *p = 0;
    draw_status_line(0, line);

    if (!count) {
        draw_status_line(26, "LIST IS EMPTY");
        draw_status_line(50, "ALM/HASH:EXIT");
        return;
    }

    if (s_loot_sel >= count) {
        s_loot_sel = (uint8_t)(count - 1u);
    }
    const LootEntry *e = loot_at(s_loot_sel);
    fmt_mhz(e->f10, fbuf);
    gfx_text2_right(127, 10, fbuf);

    p = line;
    p = put_str(p, band_at(e->band)->name);
    *p++ = ' ';
    p = put_str(p, mod_name(e->mod));
    p = put_str(p, " R");
    p = put_u32(p, e->rssi, 2u);
    p = put_str(p, " ALM:EXIT");
    *p = 0;
    draw_status_line(26, line);

    gfx_fill_rect(0, 34, 128u, 8u, 0u);
    gfx_bar(0, 35, 127u, 6u, e->rssi, 100u);

    if (s_loot_sel < s_loot_top) {
        s_loot_top = s_loot_sel;
    } else if (s_loot_sel > s_loot_top + 2u) {
        s_loot_top = (uint8_t)(s_loot_sel - 2u);
    }
    if (s_loot_top + 3u > count) {
        s_loot_top = count > 3u ? (uint8_t)(count - 3u) : 0u;
    }

    for (uint8_t row = 0; row < 3u; row++) {
        uint8_t idx = (uint8_t)(s_loot_top + row);
        if (idx >= count) {
            break;
        }
        const LootEntry *it = loot_at(idx);
        fmt_mhz(it->f10, fbuf);
        p = line;
        p = put_str(p, idx == s_loot_sel ? ">" : " ");
        uint8_t fl = loot_flags(idx);
        *p++ = fl == LOOT_BLACK ? '-' : (fl == LOOT_WHITE ? '+' : ' ');
        p = put_u32(p, (uint32_t)idx + 1u, 2u);
        *p++ = ' ';
        p = put_str(p, fbuf);
        *p++ = ' ';
        p = put_str(p, band_at(it->band)->name);
        *p = 0;
        draw_status_line((uint8_t)(42u + row * 8u), line);
    }
}

static void draw_ui(void)
{
    if (s_edit) {
        draw_edit();
    } else if (s_screen == SCREEN_LOOT) {
        draw_loot();
    } else if (bandapp_active()) {
        draw_band();
    } else if (fc_active()) {
        draw_fc();
    } else if (scan_active()) {
        draw_scan();
    } else {
        draw_vfo();
    }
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
    uint8_t k = ev->pressed;

    if (k == 11u && count && s_loot_sel > 0u) {
        s_loot_sel--;
    } else if (k == 13u && count && s_loot_sel + 1u < count) {
        s_loot_sel++;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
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
    case 12u: /* MENU */
    case KEY_PTT:
        if (count) {
            radio_tune(loot_at(s_loot_sel)->f10, true);
            s_screen = SCREEN_VFO;
        }
        break;
    case 14u: /* STAR — delete */
        if (count) {
            loot_remove(s_loot_sel);
            if (s_loot_sel && s_loot_sel >= loot_count()) {
                s_loot_sel--;
            }
        }
        break;
    case 16u: /* ALARM */
    case 15u: /* HASH */
        s_screen = SCREEN_VFO;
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
        radio_step(ev->repeat == 11u ? +1 : -1);
        return;
    }

    if (k <= 9u) {
        /* 0/4/5 с удержанием запускают приложения: короткое нажатие
         * вводит цифру только после отпускания. */
        if (k == 0u || k == 4u || k == 5u) {
            s_deferred_digit = k;
            return;
        }
        s_deferred_digit = 0u;
        stop_modes();
        edit_start(EDIT_VFO);
        edit_add(k);
        return;
    }

    if (k == 11u || k == 13u) { /* UP/DOWN */
        stop_modes();
        radio_step(k == 11u ? +1 : -1);
        return;
    }

    if (k == KEY_PTT) {
        if (scan_active()) {
            scan_capture();
        } else if (fc_active()) {
            fc_stop(true);
        } else {
            radio_apply();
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
    if (ev->held == 12u) { /* MENU long: loot */
        if (scan_active()) scan_stop();
        if (fc_active()) fc_stop(false);
        s_screen = SCREEN_LOOT;
        s_loot_sel = 0u;
        s_loot_top = 0u;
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
    if (ev->held == KEY_PTT) { /* PTT long: в loot */
        if (!scan_active() && !fc_active()) {
            loot_manual_add();
            set_msg("LOOT ADDED");
        }
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    if (s_deferred_digit && ev->released == s_deferred_digit) {
        uint8_t d = s_deferred_digit;
        s_deferred_digit = 0u;
        stop_modes();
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
            Vfo *v = &vfos[active_vfo];
            v->mod = (uint8_t)((v->mod + 1u) % (MOD_WFM + 1u));
            radio_apply();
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
        }
        break;
    case 10u: /* SIDE2 — ниже диапазон */
        if (fc_active()) {
            fc_band_step(-1);
        } else if (!s_edit) {
            stop_modes();
            radio_next_band(-1);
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
    hal_init();
    lcd_init();
    keys_init();
    uart_init(UART_BAUD_DEFAULT);
    uart_puts("RT860 ALPHA\n");
    w25q_init();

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

    for (;;) {
        KeyEvent ev = keys_poll();

        if (cmd_poll()) {
            last_draw = 0u;
        }

        if (ev.pressed != KEY_NONE || ev.held != KEY_NONE ||
            ev.released != KEY_NONE || ev.repeat != KEY_NONE) {
            if (s_edit) {
                handle_edit_key(&ev);
            } else if (s_screen == SCREEN_LOOT) {
                handle_loot_key(&ev);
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

        if (last_draw == 0u || (uint32_t)(now - last_draw) >= 150u) {
            bool msg_active = s_msg[0] &&
                              (int32_t)(s_msg_until - now) > 0;
            /* На SI в режиме VFO без сообщения экран не меняется сам:
               не гоняем полную отрисовку каждые 150 мс. */
            bool si_idle = !s_edit && s_screen == SCREEN_VFO &&
                           !scan_active() && !bandapp_active() && !fc_active() &&
                           vfos[active_vfo].radio == DEV_SI;
            bool redraw = last_draw == 0u || !si_idle || msg_active ||
                          s_msg_shown;

            last_draw = now;
            if (redraw) {
                draw_ui();
                s_msg_shown = msg_active;
            }
        }

        delay_ms(5u);
    }
}
