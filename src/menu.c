#include "menu.h"

#include "battery.h"
#include "fc.h"
#include "gfx.h"
#include "radio.h"
#include "scan.h"
#include "settings.h"

#include <stddef.h>

/* Полноэкранное меню ниже статусной строки, по образцу SETTINGS в
 * rt880-fw: страница в заголовке, шесть видимых строк, без подсказки. */
#define STATUS_H  9u
#define ROW_H     9u
#define VISIBLE   6u
#define STACK_MAX 4u

typedef struct {
    const char *name;
    const char *(*value)(void);
    void (*change)(int8_t dir);
    int8_t next; /* >= 0 — подстраница */
} MenuItem;

typedef struct {
    const char *title;
    const MenuItem *items;
    uint8_t count;
} MenuPage;

enum {
    PAGE_MAIN = 0,
    PAGE_SCAN,
    PAGE_RADIO,
    PAGE_EQ,
    PAGE_DISPLAY,
    PAGE_BATTERY,
    PAGE_RECEIVER,
    PAGE_MULTI,
    PAGE_BUTTONS,
    PAGE_COUNT
};

static char s_value[16];

static char *put_u32(char *p, uint32_t value)
{
    char tmp[10];
    uint8_t n = 0u;
    do {
        tmp[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && n < sizeof(tmp));
    while (n) {
        *p++ = tmp[--n];
    }
    *p = 0;
    return p;
}

static const char *value_onoff(bool on)
{
    return on ? "On" : "Off";
}

static const char *value_na(void)
{
    return "N/A";
}

static const char *format_ms(uint32_t ms)
{
    char *p = s_value;

    if (ms == 0xFFFFFFFFu) {
        return "None";
    }
    if (ms == 0u) {
        return "0";
    }
    if (ms >= 60000u && ms % 60000u == 0u) {
        p = put_u32(p, ms / 60000u);
        *p++ = 'm';
        *p = 0;
    } else if (ms >= 1000u && ms % 1000u == 0u) {
        p = put_u32(p, ms / 1000u);
        *p++ = 's';
        *p = 0;
    } else {
        p = put_u32(p, ms);
        *p++ = 'm';
        *p++ = 's';
        *p = 0;
    }
    return s_value;
}

/* ─── MAIN ─────────────────────────────────────────────────────── */

static const char *value_active_vfo(void)
{
    return active_vfo ? "B" : "A";
}

static void change_active_vfo(int8_t dir)
{
    (void)dir;
    radio_select_vfo(active_vfo ? 0u : 1u);
}

static const char *value_tx_enable(void)
{
    return value_onoff(radio_tx_enabled());
}

static const char *value_tx_power(void)
{
    return radio_tx_power_low() ? "LOW" : "HI";
}

static const char *value_ptt_lock(void)
{
    return value_onoff(settings_ptt_lock());
}

static void change_tx_enable(int8_t dir) { radio_tx_enable_adjust(dir); }
static void change_tx_power(int8_t dir) { radio_tx_power_adjust(dir); }
static void change_ptt_lock(int8_t dir) { settings_ptt_lock_adjust(dir); }

/* ─── SCAN ─────────────────────────────────────────────────────── */

static const char *value_sql_open(void)
{
    return format_ms((uint32_t)radio_sql_open_level() * 100u);
}

static const char *value_sql_close(void)
{
    return format_ms((uint32_t)radio_sql_close_level() * 100u);
}

static const char *value_listen(void) { return scan_listen_name(); }
static const char *value_stay(void) { return scan_stay_name(); }
static const char *value_scan_step(void) { return scan_step_name(); }
static const char *value_scan_skip(void)
{
    return value_onoff(scan_skip_garbage());
}
static const char *value_scan_autoblack(void)
{
    if (!scan_auto_blacklist()) {
        return "Off";
    }
    char *p = s_value;
    p = put_u32(p, scan_auto_blacklist());
    *p++ = ' ';
    *p++ = 'h';
    *p++ = 'i';
    *p++ = 't';
    *p++ = 's';
    *p = 0;
    return s_value;
}
static const char *value_scan_lists(void)
{
    return value_onoff(scan_use_lists());
}
static const char *value_scan_delay(void)
{
    char *p = s_value;
    p = put_u32(p, scan_delay_us());
    *p++ = 'u';
    *p++ = 's';
    *p = 0;
    return s_value;
}

static void change_sql_open(int8_t dir) { radio_sql_open_adjust(dir); }
static void change_sql_close(int8_t dir) { radio_sql_close_adjust(dir); }
static void change_fc_time(int8_t dir) { fc_time_adjust(dir); }
static void change_listen(int8_t dir) { scan_listen_adjust(dir); }
static void change_stay(int8_t dir) { scan_stay_adjust(dir); }
static void change_scan_step(int8_t dir) { scan_step_adjust(dir); }
static void change_scan_skip(int8_t dir) { scan_skip_garbage_adjust(dir); }
static void change_scan_mode(int8_t dir) { scan_mode_adjust(dir); }
static void change_scan_autoblack(int8_t dir) { scan_auto_blacklist_adjust(dir); }
static void change_scan_lists(int8_t dir) { scan_use_lists_adjust(dir); }
static void change_scan_delay(int8_t dir) { scan_delay_adjust(dir); }

/* ─── RADIO ────────────────────────────────────────────────────── */

static const char *value_filter_bound(void) { return radio_bound_name(); }
static const char *value_tx_time(void) { return radio_tx_time_name(); }
static const char *value_busy_tx(void) { return value_onoff(radio_busy_tx()); }
static const char *value_deviation(void)
{
    char *p = s_value;
    p = put_u32(p, radio_deviation());
    (void)p;
    return s_value;
}
static const char *value_mic(void)
{
    char *p = s_value;
    p = put_u32(p, radio_mic());
    (void)p;
    return s_value;
}

static void change_filter_bound(int8_t dir) { radio_bound_adjust(dir); }
static void change_tx_time(int8_t dir) { radio_tx_time_adjust(dir); }
static void change_busy_tx(int8_t dir) { radio_busy_tx_adjust(dir); }
static void change_deviation(int8_t dir) { radio_deviation_adjust(dir); }
static void change_mic(int8_t dir) { radio_mic_adjust(dir); }

/* ─── EQUALIZER ────────────────────────────────────────────────── */

static const char *value_eq(uint8_t index)
{
    int db = (int)settings_eq(index) - 4;
    char *p = s_value;
    if (db >= 0) {
        *p++ = '+';
        p = put_u32(p, (uint32_t)db);
    } else {
        *p++ = '-';
        p = put_u32(p, (uint32_t)(-db));
    }
    *p++ = 'd';
    *p++ = 'B';
    *p = 0;
    return s_value;
}

static const char *value_eq_rx300(void) { return value_eq(0u); }
static const char *value_eq_rx3k(void) { return value_eq(1u); }
static const char *value_eq_tx300(void) { return value_eq(2u); }
static const char *value_eq_tx3k(void) { return value_eq(3u); }

static void change_eq(uint8_t index, int8_t dir)
{
    settings_eq_adjust(index, dir);
    radio_apply_af_eq();
}
static void change_eq_rx300(int8_t dir) { change_eq(0u, dir); }
static void change_eq_rx3k(int8_t dir) { change_eq(1u, dir); }
static void change_eq_tx300(int8_t dir) { change_eq(2u, dir); }
static void change_eq_tx3k(int8_t dir) { change_eq(3u, dir); }

/* ─── DISPLAY ──────────────────────────────────────────────────── */

static const char *value_smeter(void) { return value_onoff(settings_smeter()); }
static const char *value_level(void) { return value_onoff(settings_show_level()); }

static void change_smeter(int8_t dir) { settings_smeter_adjust(dir); }
static void change_level(int8_t dir) { settings_show_level_adjust(dir); }

/* ─── BATTERY ──────────────────────────────────────────────────── */

static const char *value_bat_voltage(void)
{
    uint8_t v = battery_voltage_01v();
    char *p = s_value;

    if (!battery_valid()) {
        return "--";
    }
    p = put_u32(p, v / 10u);
    *p++ = '.';
    *p++ = (char)('0' + (v % 10u));
    *p++ = 'V';
    *p = 0;
    return s_value;
}

static const char *value_bat_level(void)
{
    char *p = s_value;
    p = put_u32(p, battery_level());
    *p++ = '/';
    p = put_u32(p, 15u);
    (void)p;
    return s_value;
}

static const char *value_bat_style(void) { return settings_bat_style_name(); }
static void change_bat_style(int8_t dir) { settings_bat_style_adjust(dir); }

/* ─── RECEIVER ─────────────────────────────────────────────────── */

static const char *value_mod(void) { return mod_name(vfos[active_vfo].mod); }
static const char *value_sql(void)
{
    char *p = s_value;
    p = put_u32(p, radio_sql_level());
    (void)p;
    return s_value;
}
static const char *value_step(void) { return radio_step_name(); }
static const char *value_filter(void) { return radio_filter_name(); }
static const char *value_radio(void) { return radio_receiver_name(); }
static const char *value_bw(void) { return radio_bw_name(); }
static const char *value_gain(void) { return radio_gain_name(); }
static const char *value_afc(void) { return radio_afc_name(); }

static void change_step(int8_t dir) { radio_step_adjust(dir); }
static void change_filter(int8_t dir) { radio_filter_adjust(dir); }
static void change_radio(int8_t dir) { radio_receiver_adjust(dir); }
static void change_mod(int8_t dir) { radio_mod_adjust(dir); }
static void change_bw(int8_t dir) { radio_bw_adjust(dir); }
static void change_sql(int8_t dir) { radio_sql_adjust(dir); }
static void change_gain(int8_t dir) { radio_gain_adjust(dir); }
static void change_afc(int8_t dir) { radio_afc_adjust(dir); }

static const MenuItem MAIN_ITEMS[] = {
    { "Scan",       NULL, NULL,             PAGE_SCAN },
    { "Radio",      NULL, NULL,             PAGE_RADIO },
    { "Equalizer",  NULL, NULL,             PAGE_EQ },
    { "Display",    NULL, NULL,             PAGE_DISPLAY },
    { "Battery",    NULL, NULL,             PAGE_BATTERY },
    { "Receiver",   NULL, NULL,             PAGE_RECEIVER },
    { "Multiwatch", NULL, NULL,             PAGE_MULTI },
    { "Buttons",    NULL, NULL,             PAGE_BUTTONS },
    { "Beep",       value_na, NULL,         -1 },
    { "Main app",   value_na, NULL,         -1 },
    { "TX enable",  value_tx_enable, change_tx_enable, -1 },
    { "TX power",   value_tx_power, change_tx_power, -1 },
    { "Lock PTT",   value_ptt_lock, change_ptt_lock, -1 },
    { "Keylock",    value_na, NULL,         -1 },
    { "Active VFO", value_active_vfo, change_active_vfo, -1 },
};

static const MenuItem SCAN_ITEMS[] = {
    { "Step",         value_scan_step,    change_scan_step,    -1 },
    { "SQL open",     value_sql_open,     change_sql_open,     -1 },
    { "SQL close",    value_sql_close,    change_sql_close,    -1 },
    { "FC time",      fc_time_name,       change_fc_time,      -1 },
    { "Listen t/o",   value_listen,       change_listen,       -1 },
    { "Stay time",    value_stay,         change_stay,         -1 },
    { "Skip X_X",     value_scan_skip,    change_scan_skip,    -1 },
    { "Battery save", value_na,           NULL,                -1 },
    { "Scan mode",    scan_mode_name,     change_scan_mode,    -1 },
    { "Auto black",   value_scan_autoblack, change_scan_autoblack, -1 },
    { "Scanlist",     value_scan_lists,   change_scan_lists,   -1 },
    { "Scan delay",   value_scan_delay,   change_scan_delay,   -1 },
};

static const MenuItem RADIO_ITEMS[] = {
    { "DTMF decode", value_na,          NULL,               -1 },
    { "Filter bound", value_filter_bound, change_filter_bound, -1 },
    { "SI power off", value_na,         NULL,               -1 },
    { "STE",         value_na,          NULL,               -1 },
    { "Priority",    value_na,          NULL,               -1 },
    { "Mic",         value_mic,         change_mic,         -1 },
    { "Upconv",      value_na,          NULL,               -1 },
    { "TX time",     value_tx_time,     change_tx_time,     -1 },
    { "Busy TX",     value_busy_tx,     change_busy_tx,     -1 },
    { "Rep STE",     value_na,          NULL,               -1 },
    { "Deviation",   value_deviation,   change_deviation,   -1 },
};

static const MenuItem EQ_ITEMS[] = {
    { "RX 300Hz", value_eq_rx300, change_eq_rx300, -1 },
    { "RX 3kHz",  value_eq_rx3k,  change_eq_rx3k,  -1 },
    { "TX 300Hz", value_eq_tx300, change_eq_tx300, -1 },
    { "TX 3kHz",  value_eq_tx3k,  change_eq_tx3k,  -1 },
};

static const MenuItem DISPLAY_ITEMS[] = {
    { "Gamma",        value_na,      NULL,           -1 },
    { "BL SQL mode",  value_na,      NULL,           -1 },
    { "CH display",   value_na,      NULL,           -1 },
    { "Level in VFO", value_level,   change_level,   -1 },
    { "Always RSSI",  value_na,      NULL,           -1 },
    { "S-meter",      value_smeter,  change_smeter,  -1 },
};

static const MenuItem BATTERY_ITEMS[] = {
    { "Bat type",  value_na,         NULL,              -1 },
    { "Bat style", value_bat_style,  change_bat_style,  -1 },
    { "BAT cal",   value_na,         NULL,              -1 },
    { "Voltage",   value_bat_voltage, NULL,             -1 },
    { "Level",     value_bat_level,  NULL,              -1 },
};

static const MenuItem MULTI_ITEMS[] = {
    { "VFO A", value_na, NULL, -1 },
    { "VFO B", value_na, NULL, -1 },
};

static const MenuItem BUTTON_ITEMS[] = {
    { "Key map", value_na, NULL, -1 },
};

static const MenuItem RECEIVER_ITEMS[] = {
    { "Step",   value_step,   change_step,   -1 },
    { "Filter", value_filter, change_filter, -1 },
    { "Radio",  value_radio,  change_radio,  -1 },
    { "Mod",    value_mod,    change_mod,    -1 },
    { "BW",     value_bw,     change_bw,     -1 },
    { "SQL",    value_sql,    change_sql,    -1 },
    { "Gain",   value_gain,   change_gain,   -1 },
    { "AFC",    value_afc,    change_afc,    -1 },
};

#define COUNT(a) ((uint8_t)(sizeof(a) / sizeof((a)[0])))

static const MenuPage PAGES[PAGE_COUNT] = {
    { "SETTINGS", MAIN_ITEMS,     COUNT(MAIN_ITEMS) },
    { "SCAN",     SCAN_ITEMS,     COUNT(SCAN_ITEMS) },
    { "RADIO",    RADIO_ITEMS,    COUNT(RADIO_ITEMS) },
    { "EQUAL",    EQ_ITEMS,       COUNT(EQ_ITEMS) },
    { "DISPLAY",  DISPLAY_ITEMS,  COUNT(DISPLAY_ITEMS) },
    { "BATTERY",  BATTERY_ITEMS,  COUNT(BATTERY_ITEMS) },
    { "RECEIVER", RECEIVER_ITEMS, COUNT(RECEIVER_ITEMS) },
    { "MULTI",    MULTI_ITEMS,    COUNT(MULTI_ITEMS) },
    { "BUTTONS",  BUTTON_ITEMS,   COUNT(BUTTON_ITEMS) },
};

static bool s_open;
static uint8_t s_depth;
static uint8_t s_page[STACK_MAX];
static uint8_t s_sel[STACK_MAX];
static uint8_t s_top[STACK_MAX];

static const MenuPage *current_page(void)
{
    return &PAGES[s_page[s_depth]];
}

static void clamp_top(void)
{
    uint8_t count = current_page()->count;
    uint8_t sel = s_sel[s_depth];

    if (sel < s_top[s_depth]) {
        s_top[s_depth] = sel;
    } else if (sel >= s_top[s_depth] + VISIBLE) {
        s_top[s_depth] = (uint8_t)(sel - VISIBLE + 1u);
    }
    if (s_top[s_depth] + VISIBLE > count) {
        s_top[s_depth] = count > VISIBLE ? (uint8_t)(count - VISIBLE) : 0u;
    }
}

void menu_open(void)
{
    s_open = true;
    s_depth = 0u;
    s_page[0] = PAGE_MAIN;
    s_sel[0] = 0u;
    s_top[0] = 0u;
}

void menu_close(void)
{
    s_open = false;
}

bool menu_is_open(void)
{
    return s_open;
}

void menu_draw(void)
{
    const MenuPage *page;
    char buf[8];

    if (!s_open) {
        return;
    }
    page = current_page();
    clamp_top();

    gfx_fill_rect(0, 0, GFX_WIDTH, STATUS_H - 1u, 0u);
    gfx_hline(0, STATUS_H - 1u, GFX_WIDTH, 1u);
    gfx_text_small(0, 0, page->title);
    if (page->count > VISIBLE) {
        char *p = buf;
        p = put_u32(p, (uint32_t)(s_sel[s_depth] + 1u));
        *p++ = '/';
        p = put_u32(p, page->count);
        (void)p;
        gfx_text_small_right(127, 0, buf);
    }

    gfx_fill_rect(0, STATUS_H, GFX_WIDTH, GFX_HEIGHT - STATUS_H, 0u);
    for (uint8_t i = 0u; i < VISIBLE; i++) {
        uint8_t idx = (uint8_t)(s_top[s_depth] + i);
        uint8_t y;
        if (idx >= page->count) {
            break;
        }
        y = (uint8_t)(STATUS_H + i * ROW_H + 1u);
        gfx_text_small(1, y, page->items[idx].name);
        if (page->items[idx].value) {
            gfx_text_small_right(127, y, page->items[idx].value());
        } else if (page->items[idx].next >= 0) {
            gfx_text_small_right(127, y, ">");
        }
    }

    uint8_t sy = (uint8_t)(STATUS_H + (s_sel[s_depth] - s_top[s_depth]) * ROW_H);
    gfx_invert_rect(0, sy, GFX_WIDTH, ROW_H);
}

static void move(int8_t dir)
{
    uint8_t count = current_page()->count;
    s_sel[s_depth] = (uint8_t)((s_sel[s_depth] + count +
                               (dir > 0 ? 1u : count - 1u)) % count);
}

static void enter(void)
{
    const MenuItem *item = &current_page()->items[s_sel[s_depth]];

    if (item->next < 0 || s_depth + 1u >= STACK_MAX) {
        return;
    }
    s_depth++;
    s_page[s_depth] = (uint8_t)item->next;
    s_sel[s_depth] = 0u;
    s_top[s_depth] = 0u;
}

static void back(void)
{
    if (s_depth) {
        s_depth--;
        clamp_top();
    } else {
        menu_close();
    }
}

bool menu_key(const KeyEvent *ev)
{
    if (!s_open) {
        return false;
    }

    if (ev->held == 12u) { /* повторное удержание MENU — закрыть */
        menu_close();
        return true;
    }
    if (ev->released == 12u && ev->was_long) {
        return true; /* отпускание клавиши, которой меню открыли */
    }
    if (ev->pressed == 11u || ev->repeat == 11u) {
        move(-1);
        return true;
    }
    if (ev->pressed == 13u || ev->repeat == 13u) {
        move(+1);
        return true;
    }
    if (ev->released == 17u || ev->released == 10u) {
        const MenuItem *item = &current_page()->items[s_sel[s_depth]];
        if (item->change) {
            item->change(ev->released == 17u ? +1 : -1);
        }
        return true;
    }
    if (ev->released == 12u) { /* MENU — войти в подменю */
        enter();
        return true;
    }
    if (ev->released == 15u) { /* HASH — назад */
        back();
        return true;
    }
    if (ev->released == 16u || ev->released == 14u || ev->released == 18u) {
        menu_close(); /* ALARM/STAR/PTT — закрыть */
        return true;
    }
    return true;
}
