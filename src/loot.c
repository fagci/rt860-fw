#include "loot.h"
#include "radio.h"

static LootEntry s_items[LOOT_MAX];
static uint8_t s_count;

void loot_clear(void)
{
    s_count = 0u;
}

uint8_t loot_count(void)
{
    return s_count;
}

const LootEntry *loot_at(uint8_t index)
{
    if (index >= s_count) {
        return &s_items[0];
    }
    return &s_items[index];
}

static bool same_freq(uint32_t a, uint32_t b)
{
    uint32_t d = a > b ? a - b : b - a;
    return d < 300u; /* 3 kHz */
}

int loot_add(uint32_t f10, uint8_t mod, uint8_t band, uint8_t rssi)
{
    for (uint8_t i = 0; i < s_count; i++) {
        if (same_freq(s_items[i].f10, f10)) {
            if (rssi > s_items[i].rssi) {
                s_items[i].rssi = rssi;
            }
            return (int)i;
        }
    }

    uint8_t stop = s_count;
    if (s_count >= LOOT_MAX) {
        /* Записи из чёрного/белого списка не вытесняем. */
        int drop = -1;
        for (int i = (int)s_count - 1; i >= 0; i--) {
            if (!s_items[i].flags) {
                drop = i;
                break;
            }
        }
        if (drop < 0) {
            return -1;
        }
        stop = (uint8_t)drop;
    } else {
        s_count++;
    }

    for (uint8_t i = stop; i > 0u; i--) {
        s_items[i] = s_items[i - 1u];
    }

    s_items[0].f10 = f10;
    s_items[0].mod = mod;
    s_items[0].band = band;
    s_items[0].rssi = rssi;
    s_items[0].flags = 0u;
    return 0;
}

void loot_remove(uint8_t index)
{
    if (index >= s_count) {
        return;
    }
    for (uint8_t i = index; i + 1u < s_count; i++) {
        s_items[i] = s_items[i + 1u];
    }
    s_count--;
}

bool loot_contains(uint32_t f10)
{
    for (uint8_t i = 0; i < s_count; i++) {
        if (same_freq(s_items[i].f10, f10)) {
            return true;
        }
    }
    return false;
}

int loot_mark(uint32_t f10, uint8_t mod, uint8_t band, uint8_t flags)
{
    int idx = -1;
    for (uint8_t i = 0; i < s_count; i++) {
        if (same_freq(s_items[i].f10, f10)) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        idx = loot_add(f10, mod, band, 0u);
        if (idx < 0) {
            return -1;
        }
    }
    s_items[idx].flags = (uint8_t)(flags & (LOOT_BLACK | LOOT_WHITE));
    return idx;
}

void loot_toggle_flag(uint8_t index, uint8_t flag)
{
    if (index >= s_count || (flag != LOOT_BLACK && flag != LOOT_WHITE)) {
        return;
    }
    uint8_t flags = s_items[index].flags;
    flags = (uint8_t)(flags & ~(LOOT_BLACK | LOOT_WHITE));
    if ((s_items[index].flags & flag) == 0u) {
        flags |= flag;
    }
    s_items[index].flags = flags;
}

bool loot_skip(uint32_t f10, uint32_t tol)
{
    for (uint8_t i = 0; i < s_count; i++) {
        if (!s_items[i].flags) {
            continue;
        }
        uint32_t d = s_items[i].f10 > f10 ? s_items[i].f10 - f10
                                          : f10 - s_items[i].f10;
        if (d <= tol) {
            return true; /* и чёрный, и белый в обычном скане пропускаем */
        }
    }
    return false;
}

uint8_t loot_flags(uint8_t index)
{
    if (index >= s_count) {
        return 0u;
    }
    return s_items[index].flags;
}

void loot_manual_add(void)
{
    Vfo *v = &vfos[active_vfo];
    loot_add(v->f10, v->mod, v->band, radio_rssi_percent());
}
