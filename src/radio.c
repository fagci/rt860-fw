#include "bands.h"
#include "bk4819.h"
#include "hal.h"
#include "radio.h"
#include "si4732.h"

#define ANT_SPLIT_VHF_UHF 28000000u /* 280 MHz, 10 Hz units */
#define FM_LOW  6400000u            /* 64 MHz */
#define FM_HIGH 10800000u           /* 108 MHz */
#define HF_LOW  1800000u            /* 18 MHz */
#define HF_HIGH 3000000u            /* 30 MHz */
#define BK_HIGH 134000000u

#define AUDIO_PIN 6u
#define SQL_THRESHOLD 15u

Vfo vfos[2];
uint8_t active_vfo;

static uint8_t s_ant_mode; /* 0 auto, 1 VHF, 2 UHF, 3 HF */
static uint8_t s_conn_mode; /* 0 auto, 1 A(0x20), 2 B(0x04), 3 A|B, 4 none */
static bool s_audio;
static bool s_sql_forced;
static uint8_t s_rssi_pct;
static int16_t s_rssi_dbm;
static bool s_rssi_valid;

static SiMode si_mode_of(uint8_t mod)
{
    switch (mod) {
    case MOD_AM: return SI_MODE_AM;
    case MOD_LSB: return SI_MODE_LSB;
    case MOD_USB: return SI_MODE_USB;
    default: return SI_MODE_FM;
    }
}

/* Как Radio_PickDevice в rt880-fw: SI — ниже 18 МГц, AM/SSB до 30 МГц и
 * FM-вещание 64–108 МГц; остальное — BK4819. */
static uint8_t pick_device(uint32_t f10, uint8_t mod)
{
    if (mod == MOD_WFM && f10 >= FM_LOW && f10 <= FM_HIGH) {
        return DEV_SI;
    }
    if (f10 < HF_LOW) {
        return DEV_SI;
    }
    if (f10 < HF_HIGH && (mod == MOD_AM || mod == MOD_LSB || mod == MOD_USB)) {
        return DEV_SI;
    }
    return DEV_BK;
}

static bool device_covers(uint8_t dev, uint32_t f10)
{
    if (dev == DEV_SI) {
        return (f10 >= 15300u && f10 <= HF_HIGH) ||
               (f10 >= FM_LOW && f10 <= FM_HIGH);
    }
    return f10 >= HF_LOW && f10 <= BK_HIGH;
}

static uint16_t auto_filter(uint32_t f10)
{
    if (f10 < HF_HIGH) {
        return BK_FILTER_HF;
    }
    /* На 172.3 МГц сток/железо даёт максимум на 0x10|0x02, выше 280 МГц
     * остаётся только 0x10. */
    return f10 < ANT_SPLIT_VHF_UHF ? BK_FILTER_VHF : BK_FILTER_UHF;
}

static uint16_t ant_filter(uint32_t f10)
{
    switch (s_ant_mode) {
    case 1: return BK_FILTER_VHF;
    case 2: return BK_FILTER_UHF;
    case 3: return BK_FILTER_HF;
    default: return auto_filter(f10);
    }
}

/* Переключатель разъёма в REG33: в AUTO КВ идёт на B, VHF/UHF на A. */
static uint16_t conn_bits(uint32_t f10)
{
    switch (s_conn_mode) {
    case 1: return BK_CONN_A;
    case 2: return BK_CONN_B;
    case 3: return BK_CONN_A | BK_CONN_B;
    case 4: return 0u;
    default: return f10 < HF_HIGH ? BK_CONN_B : 0u;
    }
}

static void apply_rf(uint32_t f10)
{
    bk_select_filter(ant_filter(f10));
    bk_select_conn(conn_bits(f10));
}

static void apply_audio_pin(void)
{
    if (vfos[active_vfo].radio == DEV_SI) {
        si_set_volume(s_audio ? 63u : 0u);
    }
    if (s_audio) {
        gpio_set(GPIOA, AUDIO_PIN);
    } else {
        gpio_clr(GPIOA, AUDIO_PIN);
    }
}

static void select_band_for_freq(Vfo *v)
{
    int idx = band_find(v->f10);
    if (idx >= 0) {
        const Band *b = band_at((uint8_t)idx);
        v->band = (uint8_t)idx;
        v->mod = b->mod;
        v->step = b->step;
    }
}

void radio_init(void)
{
    vfos[0].f10 = 10000000u; /* 100.00000 MHz */
    vfos[1].f10 = 14550000u; /* 145.50000 MHz */
    active_vfo = 0;
    for (uint8_t i = 0; i < 2; i++) {
        vfos[i].manual = 0u;
        select_band_for_freq(&vfos[i]);
        vfos[i].radio = pick_device(vfos[i].f10, vfos[i].mod);
    }
    s_ant_mode = 0u;
    s_conn_mode = 0u;
    s_audio = true;
    s_rssi_pct = 0u;
}

void radio_apply(void)
{
    Vfo *v = &vfos[active_vfo];

    if (v->manual && !device_covers(v->radio, v->f10)) {
        v->manual = 0u;
    }
    if (!v->manual) {
        v->radio = pick_device(v->f10, v->mod);
    }
    if (v->radio == DEV_SI && !si_present()) {
        if (device_covers(DEV_BK, v->f10)) {
            v->radio = DEV_BK;
            v->manual = 0u;
        } else {
            s_audio = false;
            apply_audio_pin();
            return;
        }
    }

    if (v->radio == DEV_SI) {
        bk_idle();
        apply_rf(v->f10);
        SiMode sm = si_mode_of(v->mod);
        if (sm == SI_MODE_FM && v->f10 < FM_LOW) {
            sm = SI_MODE_AM;
        }
        if (!si_acquire(sm)) {
            s_audio = false;
            apply_audio_pin();
            return;
        }
        si_tune(v->f10, sm);
        si_set_agc(sm != SI_MODE_FM, 0u);
    } else {
        si_set_volume(0u);
        apply_rf(v->f10);
        if (v->mod == MOD_AM) {
            bk_set_am();
        } else {
            bk_set_fm();
        }
        bk_tune(v->f10);
    }
    apply_audio_pin();
}

void radio_select_vfo(uint8_t index)
{
    if (index > 1u) {
        return;
    }
    active_vfo = index;
    radio_apply();
}

void radio_set_freq_only(uint32_t f10)
{
    vfos[active_vfo].f10 = f10;
    select_band_for_freq(&vfos[active_vfo]);
}

void radio_tune(uint32_t f10, bool apply)
{
    radio_set_freq_only(f10);
    if (apply) {
        radio_apply();
    }
}

/* Быстрая перестройка для сканера: без повторной инициализации тракта и
 * I2C-обращений к SI на каждом шаге (фильтр/разъём и FM уже выставлены). */
void radio_scan_tune(uint32_t f10)
{
    Vfo *v = &vfos[active_vfo];

    v->radio = DEV_BK;
    v->manual = 1u;
    v->f10 = f10;
    apply_rf(f10);
    (void)bk_tune_fast(f10);
}

static void tune_band_index(int index)
{
    const Band *b = band_at((uint8_t)index);
    Vfo *v = &vfos[active_vfo];

    v->band = (uint8_t)index;
    v->mod = b->mod;
    v->step = b->step;
    v->f10 = b->start + (b->end - b->start) / 2u;
    v->f10 -= v->f10 % b->step;
    radio_apply();
}

void radio_set_band(int index)
{
    if (index < 0) {
        index = band_first_of_type(BTYPE_AM);
    }
    tune_band_index(index);
}

void radio_next_band(int dir)
{
    tune_band_index(band_next_of_type(vfos[active_vfo].band, dir));
}

void radio_cycle_type(int dir)
{
    uint8_t type = band_at(vfos[active_vfo].band)->type;
    type = (uint8_t)((type + (dir >= 0 ? 1u : BTYPE_COUNT - 1u)) % BTYPE_COUNT);
    tune_band_index(band_first_of_type(type));
}

void radio_retune(void)
{
    Vfo *v = &vfos[active_vfo];

    if (v->radio == DEV_SI) {
        si_tune(v->f10, si_mode_of(v->mod));
    } else {
        apply_rf(v->f10);
        bk_tune(v->f10);
    }
}

void radio_step(int dir)
{
    Vfo *v = &vfos[active_vfo];
    const Band *b = band_at(v->band);
    uint32_t f = v->f10;

    if (dir > 0) {
        if (f + v->step > b->end) {
            f = b->start;
        } else {
            f += v->step;
        }
    } else {
        if (f < b->start + v->step) {
            f = b->end;
        } else {
            f -= v->step;
        }
    }
    v->f10 = f;
    radio_retune();
}

bool radio_entry(uint32_t f10)
{
    if (f10 < 15300u || f10 > BK_HIGH) {
        return false;
    }
    radio_tune(f10, true);
    return true;
}

uint8_t radio_rssi(void)
{
    uint16_t raw = radio_rssi_raw();
    return (uint8_t)(raw > 255u ? 255u : raw);
}

uint16_t radio_rssi_raw(void)
{
    Vfo *v = &vfos[active_vfo];
    if (v->radio == DEV_SI) {
        /* RSSI у SI4732 не опрашиваем: лишние I2C-чтения на каждом цикле. */
        s_rssi_valid = false;
        s_rssi_pct = 0u;
        return 0u;
    }
    uint16_t raw = bk_rssi();
    /* Как Rssi2DBm в rt880-fw: raw 9 бит -> (raw / 2) - 160 дБм. */
    s_rssi_dbm = (int16_t)((raw >> 1) - 160);
    s_rssi_valid = true;
    int32_t pct = ((int32_t)s_rssi_dbm + 120) * 100 / 80;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    s_rssi_pct = (uint8_t)pct;
    return raw;
}

int16_t radio_rssi_dbm(void)
{
    return s_rssi_dbm;
}

bool radio_rssi_valid(void)
{
    return s_rssi_valid;
}

uint8_t radio_rssi_percent(void)
{
    return s_rssi_pct;
}

void radio_update(void)
{
    (void)radio_rssi();
    if (!s_audio) {
        return;
    }
    /* У SI4732 шумодава нет — звук всегда открыт (как в rt880-fw). */
    if (vfos[active_vfo].radio == DEV_SI || radio_squelch_open()) {
        gpio_set(GPIOA, AUDIO_PIN);
    } else {
        gpio_clr(GPIOA, AUDIO_PIN);
    }
}

void radio_audio(bool on)
{
    s_audio = on;
    apply_audio_pin();
}

void radio_force_audio(bool on)
{
    if (on) {
        gpio_set(GPIOA, AUDIO_PIN);
    } else {
        gpio_clr(GPIOA, AUDIO_PIN);
    }
}

bool radio_squelch_open(void)
{
    if (vfos[active_vfo].radio == DEV_SI) {
        return true;
    }
    return s_sql_forced || s_rssi_pct >= SQL_THRESHOLD;
}

void radio_squelch_toggle(void)
{
    s_sql_forced = !s_sql_forced;
    radio_update();
}

bool radio_squelch_forced(void)
{
    return s_sql_forced;
}

const char *radio_device_name(void)
{
    return vfos[active_vfo].radio == DEV_SI ? "SI" : "BK";
}

bool radio_manual_receiver(void)
{
    return vfos[active_vfo].manual != 0u;
}

const char *radio_ant_name(void)
{
    switch (s_ant_mode) {
    case 1: return "VHF";
    case 2: return "UHF";
    case 3: return "HF";
    default:
        switch (auto_filter(vfos[active_vfo].f10)) {
        case BK_FILTER_HF: return "HF";
        case BK_FILTER_VHF: return "VHF";
        default: return "UHF";
        }
    }
}

const char *radio_conn_name(void)
{
    switch (s_conn_mode) {
    case 1: return "A";
    case 2: return "B";
    case 3: return "AB";
    case 4: return "OFF";
    default: return "AUTO";
    }
}

void radio_conn_next(void)
{
    s_conn_mode = (uint8_t)((s_conn_mode + 1u) % 5u);
    apply_rf(vfos[active_vfo].f10);
}

void radio_ant_next(void)
{
    s_ant_mode = (uint8_t)((s_ant_mode + 1u) % 4u);
    apply_rf(vfos[active_vfo].f10);
}

void radio_ant_auto(void)
{
    s_ant_mode = 0u;
    apply_rf(vfos[active_vfo].f10);
}

void radio_next_receiver(void)
{
    Vfo *v = &vfos[active_vfo];

    if (v->manual) {
        v->manual = 0u;
        v->radio = pick_device(v->f10, v->mod);
    } else {
        uint8_t auto_r = pick_device(v->f10, v->mod);
        uint8_t other = (auto_r == DEV_SI) ? DEV_BK : DEV_SI;
        if (!device_covers(other, v->f10)) {
            return;
        }
        v->manual = 1u;
        v->radio = other;
    }
    radio_apply();
}

const Band *radio_band(void)
{
    return band_at(vfos[active_vfo].band);
}
