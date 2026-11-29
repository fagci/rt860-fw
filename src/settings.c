#include "settings.h"

static bool s_smeter = true;
static bool s_show_level = true;
static bool s_ptt_lock;
static uint8_t s_bat_style; /* 0 — вольты, 1 — проценты */
static uint8_t s_eq[4] = { 4u, 4u, 4u, 4u };

bool settings_smeter(void)
{
    return s_smeter;
}

void settings_smeter_adjust(int8_t dir)
{
    (void)dir;
    s_smeter = !s_smeter;
}

bool settings_show_level(void)
{
    return s_show_level;
}

void settings_show_level_adjust(int8_t dir)
{
    (void)dir;
    s_show_level = !s_show_level;
}

uint8_t settings_bat_style(void)
{
    return s_bat_style;
}

void settings_bat_style_adjust(int8_t dir)
{
    (void)dir;
    s_bat_style = s_bat_style ? 0u : 1u;
}

const char *settings_bat_style_name(void)
{
    return s_bat_style ? "Pct" : "Volt";
}

uint8_t settings_eq(uint8_t index)
{
    return index < 4u ? s_eq[index] : 4u;
}

void settings_eq_adjust(uint8_t index, int8_t dir)
{
    if (index >= 4u) {
        return;
    }
    int v = (int)s_eq[index] + (dir > 0 ? 1 : -1);
    if (v < 0) {
        v = 8;
    } else if (v > 8) {
        v = 0;
    }
    s_eq[index] = (uint8_t)v;
}

bool settings_ptt_lock(void)
{
    return s_ptt_lock;
}

void settings_ptt_lock_adjust(int8_t dir)
{
    (void)dir;
    s_ptt_lock = !s_ptt_lock;
}
