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

    if (s_count >= LOOT_MAX) {
        for (uint8_t i = LOOT_MAX - 1u; i > 0u; i--) {
            s_items[i] = s_items[i - 1u];
        }
        s_count = LOOT_MAX - 1u;
    } else {
        for (uint8_t i = s_count; i > 0u; i--) {
            s_items[i] = s_items[i - 1u];
        }
        s_count++;
    }

    s_items[0].f10 = f10;
    s_items[0].mod = mod;
    s_items[0].band = band;
    s_items[0].rssi = rssi;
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

void loot_manual_add(void)
{
    Vfo *v = &vfos[active_vfo];
    loot_add(v->f10, v->mod, v->band, radio_rssi_percent());
}
