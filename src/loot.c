#include "loot.h"
#include "hal.h"
#include "radio.h"

static LootEntry s_items[LOOT_MAX];
static uint8_t s_count;

/* Накопление длительности: кому и сколько миллисекунд «недосчитано». */
static uint32_t s_dur_f10;
static bool s_dur_active;
static uint16_t s_dur_frac_ms;
static uint32_t s_dur_last_ms;

static uint8_t peak_of(uint16_t raw)
{
    return (uint8_t)(raw > 511u ? 255u : raw >> 1);
}

static bool same_freq(uint32_t a, uint32_t b)
{
    uint32_t d = a > b ? a - b : b - a;
    return d < 300u; /* 3 kHz */
}

static int find_freq(uint32_t f10)
{
    for (uint8_t i = 0; i < s_count; i++) {
        if (same_freq(s_items[i].f10, f10)) {
            return (int)i;
        }
    }
    return -1;
}

static bool protected_item(const LootEntry *e)
{
    return (e->flags & (LOOT_BLACK | LOOT_WHITE)) != 0u;
}

void loot_clear(void)
{
    s_count = 0u;
    s_dur_active = false;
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

uint16_t loot_age_s(uint8_t index)
{
    if (index >= s_count) {
        return 0u;
    }
    uint16_t now = (uint16_t)(millis() / 1000u);
    return (uint16_t)(now - s_items[index].last_s);
}

int loot_add(uint32_t f10, uint8_t mod, uint8_t band, uint8_t radio,
             uint16_t rssi_raw)
{
    int idx = find_freq(f10);
    if (idx >= 0) {
        LootEntry *e = &s_items[idx];
        uint8_t pk = peak_of(rssi_raw);
        if (pk > e->peak) {
            e->peak = pk;
        }
        return idx;
    }

    uint8_t stop = s_count;
    if (s_count >= LOOT_MAX) {
        /* Записи из чёрного/белого списка не вытесняем. */
        int drop = -1;
        for (int i = (int)s_count - 1; i >= 0; i--) {
            if (!protected_item(&s_items[i])) {
                drop = i;
                break;
            }
        }
        if (drop < 0) {
            return -1;
        }
        stop = (uint8_t)drop;
        if (s_dur_active && s_items[drop].f10 == s_dur_f10) {
            s_dur_active = false;
        }
    } else {
        s_count++;
    }

    for (uint8_t i = stop; i > 0u; i--) {
        s_items[i] = s_items[i - 1u];
    }

    s_items[0].f10 = f10;
    s_items[0].last_s = (uint16_t)(millis() / 1000u);
    s_items[0].dur_s = 0u;
    s_items[0].mod = mod;
    s_items[0].band = band;
    s_items[0].radio = radio;
    s_items[0].peak = peak_of(rssi_raw);
    s_items[0].flags = 0u;
    s_items[0].hits = 0u;
    return 0;
}

/* Сигнал на частоте подтверждён: обновляем запись, копим длительность,
 * считаем открытия (одно открытие шумодава, не каждый тик HOLD). */
LootEntry *loot_hit(uint32_t f10, uint8_t mod, uint8_t band, uint8_t radio,
                    uint16_t rssi_raw)
{
    int idx = find_freq(f10);
    if (idx < 0) {
        idx = loot_add(f10, mod, band, radio, rssi_raw);
        if (idx < 0) {
            return 0;
        }
    }

    LootEntry *e = &s_items[idx];
    uint32_t now = millis();

    if (!s_dur_active || s_dur_f10 != f10) {
        s_dur_active = true;
        s_dur_f10 = f10;
        s_dur_frac_ms = 0u;
        s_dur_last_ms = now;
    }
    uint32_t dms = now - s_dur_last_ms;
    s_dur_last_ms = now;
    s_dur_frac_ms += (uint16_t)(dms > 999u ? 999u : dms);
    while (s_dur_frac_ms >= 1000u) {
        s_dur_frac_ms -= 1000u;
        if (e->dur_s < 0xFFFFu) {
            e->dur_s++;
        }
    }

    if ((e->flags & LOOT_OPEN) == 0u && e->hits < 15u) {
        e->hits++;
    }
    e->flags |= LOOT_OPEN;
    e->last_s = (uint16_t)(now / 1000u);
    uint8_t pk = peak_of(rssi_raw);
    if (pk > e->peak) {
        e->peak = pk;
    }
    e->mod = mod;
    e->band = band;
    e->radio = radio;
    return e;
}

void loot_standby(void)
{
    for (uint8_t i = 0; i < s_count; i++) {
        s_items[i].flags &= (uint8_t)~LOOT_OPEN;
    }
    s_dur_active = false;
}

void loot_remove(uint8_t index)
{
    if (index >= s_count) {
        return;
    }
    if (s_dur_active && s_items[index].f10 == s_dur_f10) {
        s_dur_active = false;
    }
    for (uint8_t i = index; i + 1u < s_count; i++) {
        s_items[i] = s_items[i + 1u];
    }
    s_count--;
}

bool loot_contains(uint32_t f10)
{
    return find_freq(f10) >= 0;
}

int loot_mark(uint32_t f10, uint8_t mod, uint8_t band, uint8_t radio,
              uint8_t flags)
{
    int idx = find_freq(f10);
    if (idx < 0) {
        idx = loot_add(f10, mod, band, radio, 0u);
        if (idx < 0) {
            return -1;
        }
    }
    s_items[idx].flags = (uint8_t)((s_items[idx].flags & LOOT_OPEN) |
                                   (flags & (LOOT_BLACK | LOOT_WHITE)));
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
        if (!protected_item(&s_items[i])) {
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
    (void)loot_hit(v->f10, v->mod, v->band, v->radio, radio_rssi_raw());
}

/* Порядок сортировки общий для экрана находок и списка в сканере. */
typedef bool (*LootCmp)(const LootEntry *a, const LootEntry *b);

static uint16_t age_of(const LootEntry *e)
{
    uint16_t now = (uint16_t)(millis() / 1000u);
    return (uint16_t)(now - e->last_s);
}

static bool sort_time(const LootEntry *a, const LootEntry *b)
{
    return age_of(a) > age_of(b); /* свежие раньше */
}

static bool sort_dur(const LootEntry *a, const LootEntry *b)
{
    return a->dur_s < b->dur_s; /* дольше слушали — раньше */
}

static uint8_t bl_rank(const LootEntry *e)
{
    if (e->flags & LOOT_BLACK) {
        return 2u;
    }
    if (e->flags & LOOT_WHITE) {
        return 1u;
    }
    return 0u;
}

static bool sort_bl(const LootEntry *a, const LootEntry *b)
{
    return bl_rank(a) < bl_rank(b); /* чёрные, затем белые, затем прочие */
}

static bool sort_f(const LootEntry *a, const LootEntry *b)
{
    return a->f10 > b->f10; /* по возрастанию частоты */
}

static const LootCmp LOOT_SORTERS[LOOT_SORT_COUNT] = {
    sort_time, sort_dur, sort_bl, sort_f,
};

void loot_sort(uint8_t mode, bool reverse)
{
    if (mode >= LOOT_SORT_COUNT) {
        return;
    }
    LootCmp cmp = LOOT_SORTERS[mode];
    /* пузырёк: n ≤ 64, вызывается по нажатию — хватает */
    int n = (int)s_count;
    for (int i = 0; i + 1 < n; i++) {
        bool swapped = false;
        for (int j = 0; j + 1 < n - i; j++) {
            if (cmp(&s_items[j], &s_items[j + 1]) ^ reverse) {
                LootEntry tmp = s_items[j];
                s_items[j] = s_items[j + 1];
                s_items[j + 1] = tmp;
                swapped = true;
            }
        }
        if (!swapped) {
            break;
        }
    }
}
