#include "bands.h"
#include "bk4819.h"
#include "fc.h"
#include "gfx.h"
#include "hal.h"
#include "keys.h"
#include "lcd.h"
#include "loot.h"
#include "radio.h"
#include "scan.h"
#include "si4732.h"

#define SCREEN_VFO  0u
#define SCREEN_LOOT 1u

#define MHZ_UNITS 100000u

static uint8_t s_screen;
static uint8_t s_loot_sel;
static uint8_t s_loot_top;
static char s_msg[18];
static uint32_t s_msg_until;
static bool s_msg_shown;

static bool s_edit;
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

/* Все частоты показываем в МГц с 5 знаками — как в rt880-fw. */
static char *put_rssi(char *p)
{
    if (vfos[active_vfo].radio == DEV_SI) {
        return put_str(p, "--");
    }
    int16_t dbm = radio_rssi_dbm();
    if (dbm < 0) {
        *p++ = '-';
        dbm = (int16_t)-dbm;
    }
    p = put_u32(p, (uint32_t)dbm, 1u);
    return put_str(p, "dBm");
}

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
    if (scan_active()) {
        scan_stop();
    }
    if (fc_active()) {
        fc_stop(false);
    }
}

/* ─── Ввод частоты (стиль NumVal из rt880-fw) ────────────────────── */

static void edit_start(void)
{
    const Band *b = radio_band();
    s_edit = true;
    s_len = 0u;
    s_frac = 0u;
    s_dot = false;
    s_buf[0] = 0;
    (void)b;
    s_max_int = 1340u; /* как NumVal в rt880-fw: точка после 1340 МГц */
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
        s_edit = false;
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
        s_edit = false;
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
    stop_modes();
    radio_entry(f);
    s_edit = false;
    set_msg("TUNED");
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
    p = put_str(p, "ENTRY MHz  ");
    p = put_str(p, band_at(vfos[active_vfo].band)->name);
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
    const Band *b = band_at(vfos[active_vfo].band);
    char lo[12];
    char hi[12];
    fmt_mhz(b->start, lo);
    fmt_mhz(b->end, hi);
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

    uint8_t pct = radio_rssi_percent();
    p = line;
    p = put_str(p, "RSSI ");
    p = put_rssi(p);
    *p = 0;
    gfx_fill_rect(0, 34, 128u, 8u, 0u);
    gfx_text(0, 34, line);
    gfx_bar(56, 34, 71u, 6u, pct, 100u);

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

    draw_status_line(58, "MENU:SCAN *=VFO #=MOD");
}

static void draw_scan(void)
{
    Vfo *v = &vfos[active_vfo];
    char line[24];
    char fbuf[12];
    char *p;

    gfx_clear();

    p = line;
    p = put_str(p, scan_state() == SCAN_HOLD ? "SCAN HOLD " : "SCAN RUN  ");
    p = put_str(p, band_at(v->band)->name);
    *p = 0;
    draw_status_line(0, line);

    fmt_mhz(v->f10, fbuf);
    gfx_text2_right(127, 10, fbuf);

    uint8_t pct = radio_rssi_percent();
    p = line;
    p = put_str(p, "HIT ");
    p = put_u32(p, loot_count(), 2u);
    p = put_str(p, "  RSSI ");
    p = put_rssi(p);
    *p = 0;
    draw_status_line(26, line);

    gfx_fill_rect(0, 34, 128u, 8u, 0u);
    gfx_bar(0, 35, 127u, 6u, pct, 100u);

    draw_status_line(42, "MENU:STOP  PTT:VFO");
    draw_status_line(50, "*LONG:FC  #LONG:RX");
    draw_status_line(58, "SIDE1/2:BAND");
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
        s_edit = false;
        return;
    }

    if (!ev->released || ev->was_long) {
        return;
    }

    switch (ev->released) {
    case 14u: edit_dot(); break;      /* STAR */
    case 15u: edit_backspace(); break; /* HASH */
    case 12u: edit_confirm(); break;   /* MENU */
    case 16u: s_edit = false; break;   /* ALARM */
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

static void handle_vfo_key(const KeyEvent *ev)
{
    uint8_t k = ev->pressed;

    if (ev->repeat == 11u || ev->repeat == 13u) {
        stop_modes();
        radio_step(ev->repeat == 11u ? +1 : -1);
        return;
    }

    if (k <= 9u) {
        stop_modes();
        if (!s_edit) {
            edit_start();
        }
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

    if (ev->held == 14u) { /* STAR long: FC */
        if (fc_active()) {
            fc_stop(false);
        } else {
            if (scan_active()) scan_stop();
            fc_start();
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

    switch (ev->released) {
    case 14u: /* STAR: VFO */
        stop_modes();
        radio_select_vfo((uint8_t)(1u - active_vfo));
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
    case 12u: /* MENU: сканер */
        if (fc_active()) {
            fc_stop(false);
        } else if (scan_active()) {
            scan_stop();
        } else {
            scan_start();
        }
        break;
    case 17u: /* SIDE1 — вверх по диапазонам */
        if (!s_edit) {
            stop_modes();
            radio_next_band(+1);
        }
        break;
    case 10u: /* SIDE2 — вниз по диапазонам */
        if (!s_edit) {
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

        if (ev.pressed != KEY_NONE || ev.held != KEY_NONE ||
            ev.released != KEY_NONE || ev.repeat != KEY_NONE) {
            if (s_edit) {
                handle_edit_key(&ev);
            } else if (s_screen == SCREEN_LOOT) {
                handle_loot_key(&ev);
            } else {
                handle_vfo_key(&ev);
            }
            last_draw = 0u;
        }

        uint32_t now = millis();

        if (scan_active()) {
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
                           !scan_active() && !fc_active() &&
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
