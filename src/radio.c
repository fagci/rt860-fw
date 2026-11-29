#include "bands.h"
#include "bk4819.h"
#include "hal.h"
#include "led.h"
#include "radio.h"
#include "settings.h"
#include "si4732.h"
#include "w25q.h"

#define ANT_SPLIT_VHF_UHF 28000000u /* 280 MHz, 10 Hz units */
#define FM_LOW  6400000u            /* 64 MHz */
#define FM_HIGH 10800000u           /* 108 MHz */
#define HF_LOW  1800000u            /* 18 MHz */
#define HF_HIGH 3000000u            /* 30 MHz */
#define BK_HIGH 134000000u

#define AUDIO_PIN 6u

/* Шаги и полосы — те же таблицы, что в rt880-fw (10 Гц). */
#define STEP_COUNT 15u
static const uint32_t STEPS[STEP_COUNT] = {
    2u, 5u, 50u, 100u, 250u, 500u, 625u, 833u,
    900u, 1000u, 1250u, 2500u, 5000u, 10000u, 50000u,
};
static const char *const STEP_NAMES[STEP_COUNT] = {
    "20Hz", "50Hz", "500Hz", "1k",  "2.5k", "5k",   "6.25k", "8.33k",
    "9k",   "10k",  "12.5k", "25k", "50k",  "100k", "500k",
};
static const char *const BW_NAMES[BK_BW_COUNT] = {
    "6k", "7k", "9k", "10k", "12k", "14k", "17k", "20k", "23k", "26k",
};

Vfo vfos[2];
uint8_t active_vfo;

static uint8_t s_ant_mode; /* 0 auto, 1 VHF, 2 UHF, 3 HF */
static uint8_t s_conn_mode; /* 0 A1 (левый/основной), 1 A2 (средний/КВ) */
static bool s_bound_280 = true;
static bool s_audio;
static bool s_sql_forced;
static uint8_t s_sql_level = 2u; /* 0 = открыт, 2 = прежний порог 15% */
static uint8_t s_sql_open_level = 1u;
static uint8_t s_sql_close_level = 1u;
static uint8_t s_sql_open_cnt;
static uint8_t s_sql_close_cnt;
static bool s_sql_gate = true;
static uint8_t s_rssi_pct;
static int16_t s_rssi_dbm;
static bool s_rssi_valid;
static bool s_tx;
static bool s_tx_low;
static bool s_tx_enable = true;
static bool s_busy_tx;
static uint8_t s_tx_time_idx = 2u; /* 60 s, как прежний TOT */
static uint8_t s_deviation = 130u; /* как SET_DEVIATION в rt880-fw */
static uint8_t s_mic = 10u;
static uint32_t s_tx_start;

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
    uint32_t split = s_bound_280 ? ANT_SPLIT_VHF_UHF : 24000000u;
    return f10 < split ? BK_FILTER_VHF : BK_FILTER_UHF;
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

/* Переключатель разъёма в REG33: A1 — левый (основной), A2 — средний/КВ. */
static uint16_t conn_bits(void)
{
    return s_conn_mode ? BK_CONN_B : 0u;
}

static void apply_rf(uint32_t f10)
{
    bk_select_filter(ant_filter(f10));
    bk_select_conn(conn_bits());
}

static void set_audio_pin(bool on)
{
    if (on) {
        gpio_set(GPIOA, AUDIO_PIN);
    } else {
        gpio_clr(GPIOA, AUDIO_PIN);
    }
    led_green(on);
}

static void apply_audio_pin(void)
{
    if (vfos[active_vfo].radio == DEV_SI) {
        si_set_volume(s_audio ? 63u : 0u);
    }
    set_audio_pin(s_audio);
}

static uint8_t default_bw(uint8_t mod)
{
    return mod == MOD_AM ? 0u : 3u; /* AM — 6 кГц, FM — 10 кГц */
}

/* Сменить модуляцию и, если она изменилась, вернуть полосу по умолчанию.
 * Нужно всем путям, которые ставят mod программно (план, скан, FC, меню). */
static void set_mod(Vfo *v, uint8_t mod)
{
    if (v->mod != mod) {
        v->mod = mod;
        v->bw = default_bw(mod);
    }
}

static void select_band_for_freq(Vfo *v)
{
    int idx = band_find(v->f10);
    if (idx >= 0) {
        const Band *b = band_at((uint8_t)idx);
        v->band = (uint8_t)idx;
        set_mod(v, b->mod);
        v->step = b->step;
    }
}

/* ─── Передача ──────────────────────────────────────────────────── */

#define TX_TIME_COUNT 5u
static const char *const TX_TIME_NAMES[TX_TIME_COUNT] = {
    "Off", "30s", "60s", "2m", "5m",
};
static const uint32_t TX_TIME_MS[TX_TIME_COUNT] = {
    0u, 30000u, 60000u, 120000u, 300000u,
};

/* Заводская TX-калибровка W25Q: general 0x20 Б (маркер 9A 00, резерв на
 * 0x1000), затем 15 записей диапазонов по 0x70. Окна частот — как
 * TX_CAL_WINDOWS в rt880-fw (stock selector 0x08012A30); layout записей
 * в дампе RT-860 совпадает: devWide @3, devNarrow @10, high[16] @16,
 * low[16] @32. */
typedef struct {
    uint32_t lo;
    uint32_t hi;
    uint32_t origin;
    uint8_t band;
} TxCalWindow;

static const TxCalWindow TX_CAL_WINDOWS[] = {
    { 13600000u, 17400000u, 13500000u, 0u }, { 40000000u, 48000000u, 40000000u, 1u },
    { 1800000u, 6400000u, 1500000u, 2u },    { 6400000u, 13600000u, 6000000u, 3u },
    { 17400000u, 24000000u, 17000000u, 4u }, { 24000000u, 32000000u, 24000000u, 5u },
    { 32000000u, 40000000u, 32000000u, 6u }, { 48000000u, 56000000u, 48000000u, 7u },
    { 56000000u, 66000000u, 56000000u, 8u }, { 84000000u, 92000000u, 84000000u, 9u },
    { 92000000u, 100000000u, 92000000u, 10u }, { 100000000u, 108000000u, 100000000u, 11u },
    { 108000000u, 116000000u, 108000000u, 12u },
    { 116000000u, 124000000u, 116000000u, 13u },
    { 124000000u, 130000000u, 124000000u, 13u },
};

/* Девиация и код мощности по умолчанию — из дампа w25q_stock.bin
 * (devWide 0x34E2, high 0x37), если калибровка не читается. */
#define TX_DEV_DEFAULT   0x34E2u
#define TX_POWER_DEFAULT 0x37u

static bool tx_cal_select(uint32_t f10, uint8_t *band, uint8_t *point)
{
    for (uint8_t i = 0u; i < (uint8_t)(sizeof(TX_CAL_WINDOWS) /
                                       sizeof(TX_CAL_WINDOWS[0])); i++) {
        const TxCalWindow *w = &TX_CAL_WINDOWS[i];
        if (f10 < w->lo || f10 > w->hi) {
            continue;
        }
        uint32_t p = (f10 - w->origin) / 500000u;
        *band = w->band;
        *point = (uint8_t)(p > 15u ? 15u : p);
        return true;
    }
    return false;
}

static void tx_read_cal(uint32_t f10, uint16_t *dev, uint8_t *power)
{
    *dev = TX_DEV_DEFAULT;
    *power = TX_POWER_DEFAULT;
    if (!w25q_present()) {
        return;
    }
    uint8_t general[0x20];
    uint32_t base = 0u;
    w25q_read(base, general, sizeof(general));
    if (general[0] != 0x9Au || general[1] != 0x00u) {
        base = 0x1000u;
        w25q_read(base, general, sizeof(general));
        if (general[0] != 0x9Au || general[1] != 0x00u) {
            return;
        }
    }
    uint8_t band;
    uint8_t point;
    if (!tx_cal_select(f10, &band, &point)) {
        return;
    }
    uint8_t rec[0x70];
    w25q_read(base + 0x20u + (uint32_t)band * 0x70u, rec, sizeof(rec));
    *dev = (uint16_t)(rec[3] | ((uint16_t)rec[4] << 8));
    /* high[16] @16, low[16] @32: переключаемся между ними по длинному 9. */
    uint8_t hi = rec[16u + point];
    uint8_t lo = rec[32u + point];
    *power = s_tx_low ? lo : hi;
    if (*power == 0u) {
        *power = hi ? hi : TX_POWER_DEFAULT;
    }
}

/* PTT: передача только с BK4819 и только в FM (как rt880-fw). */
bool radio_tx(bool on)
{
    if (!on) {
        if (!s_tx) {
            return true;
        }
        s_tx = false;
        led_red(false);
        bk_tx_off();
        radio_apply();
        radio_update();
        return true;
    }
    if (s_tx) {
        return true;
    }
    Vfo *v = &vfos[active_vfo];
    if (!s_tx_enable || v->radio != DEV_BK || v->mod != MOD_FM) {
        return false;
    }
    if (s_busy_tx && radio_squelch_open()) {
        return false; /* Busy TX: не передавать при открытом шумодаве */
    }
    uint16_t dev;
    uint8_t power;
    tx_read_cal(v->f10, &dev, &power);
    dev = (uint16_t)(((uint32_t)dev * s_deviation) / 130u);
    if (!dev) {
        dev = 1u;
    }

    s_tx = true;
    s_tx_start = millis();
    set_audio_pin(false); /* динамик и зелёный LED гасим, s_audio не трогаем */
    /* Передаём в тот же разъём, что слушаем: A1 — 0x20, A2 — 0x04. */
    uint16_t conn = s_conn_mode ? BK_CONN_B : BK_CONN_A;
    bk_tune(v->f10);
    bk_apply_af_eq_tx(settings_eq(2u), settings_eq(3u));
    bk_set_mic(s_mic);
    bk_tx_on(conn, power, dev);
    led_red(true);
    return true;
}

bool radio_tx_active(void)
{
    return s_tx;
}

bool radio_tx_tot(void)
{
    uint32_t limit = TX_TIME_MS[s_tx_time_idx];
    return s_tx && limit && (uint32_t)(millis() - s_tx_start) >= limit;
}

void radio_tx_power_toggle(void)
{
    s_tx_low = !s_tx_low;
}

bool radio_tx_power_low(void)
{
    return s_tx_low;
}

void radio_tx_power_adjust(int8_t dir)
{
    (void)dir;
    /* LOW ↔ HI, как пункт TX power в rt880-fw. */
    s_tx_low = !s_tx_low;
}

bool radio_tx_enabled(void)
{
    return s_tx_enable;
}

void radio_tx_enable_adjust(int8_t dir)
{
    (void)dir;
    s_tx_enable = !s_tx_enable;
}

const char *radio_tx_time_name(void)
{
    return TX_TIME_NAMES[s_tx_time_idx];
}

void radio_tx_time_adjust(int8_t dir)
{
    s_tx_time_idx = (uint8_t)((s_tx_time_idx + TX_TIME_COUNT +
                               (dir > 0 ? 1u : TX_TIME_COUNT - 1u)) %
                              TX_TIME_COUNT);
}

bool radio_busy_tx(void)
{
    return s_busy_tx;
}

void radio_busy_tx_adjust(int8_t dir)
{
    (void)dir;
    s_busy_tx = !s_busy_tx;
}

void radio_init(void)
{
    vfos[0].f10 = 10000000u; /* 100.00000 MHz */
    vfos[1].f10 = 14550000u; /* 145.50000 MHz */
    active_vfo = 0;
    for (uint8_t i = 0; i < 2; i++) {
        vfos[i].manual = 0u;
        vfos[i].chan_mode = 0u;
        vfos[i].chan_index = 0u;
        select_band_for_freq(&vfos[i]);
        vfos[i].bw = default_bw(vfos[i].mod);
        vfos[i].radio = pick_device(vfos[i].f10, vfos[i].mod);
    }
    s_ant_mode = 0u;
    s_conn_mode = 0u;
    s_audio = true;
    s_tx_low = true; /* TX по умолчанию — LOW */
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
        bk_set_bw(v->bw);
        bk_apply_af_eq_rx(settings_eq(0u), settings_eq(1u));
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

/* Программная смена модуляции (план, скан, FC, loot): полоса BK должна
 * соответствовать новому режиму, но пользовательская настройка BW в рамках
 * той же модуляции сохраняется. */
void radio_set_mod(uint8_t mod)
{
    vfos[active_vfo].chan_mode = 0u;
    set_mod(&vfos[active_vfo], mod);
}

void radio_set_freq_only(uint32_t f10)
{
    vfos[active_vfo].f10 = f10;
    select_band_for_freq(&vfos[active_vfo]);
}

void radio_tune(uint32_t f10, bool apply)
{
    vfos[active_vfo].chan_mode = 0u;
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

    v->chan_mode = 0u;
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

    v->chan_mode = 0u;
    v->band = (uint8_t)index;
    set_mod(v, b->mod);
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

static bool band_on_si(int index)
{
    const Band *b = band_at((uint8_t)index);
    uint32_t center = b->start + (b->end - b->start) / 2u;
    return b->selectable && device_covers(DEV_SI, center);
}

/* SIDE1/2 на SI листают только диапазоны, которые принимает SI4732:
 * FMBC -> LW (оборот), а не 2M/BK с чужим шумодавом. */
void radio_next_band(int dir)
{
    int cur = vfos[active_vfo].band;
    uint32_t key = band_at((uint8_t)cur)->start;
    int best = -1;

    for (uint8_t i = 0; i < bands_count(); i++) {
        if ((int)i == cur || !band_on_si((int)i)) {
            continue;
        }
        uint32_t s = band_at(i)->start;
        if (dir > 0) {
            if (s > key && (best < 0 || s < band_at((uint8_t)best)->start)) {
                best = (int)i;
            }
        } else {
            if (s < key && (best < 0 || s > band_at((uint8_t)best)->start)) {
                best = (int)i;
            }
        }
    }
    if (best < 0) {
        for (uint8_t i = 0; i < bands_count(); i++) {
            if (!band_on_si((int)i)) {
                continue;
            }
            if (best < 0 ||
                (dir > 0 ? band_at(i)->start < band_at((uint8_t)best)->start
                         : band_at(i)->start > band_at((uint8_t)best)->start)) {
                best = (int)i;
            }
        }
    }
    if (best >= 0) {
        tune_band_index(best);
    }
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

    v->chan_mode = 0u;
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
    if (s_tx) {
        return; /* RSSI/шумодав во время передачи не трогаем */
    }
    (void)radio_rssi();
    if (!s_audio) {
        return;
    }
    /* У SI4732 шумодава нет — звук всегда открыт (как в rt880-fw). */
    if (vfos[active_vfo].radio == DEV_SI) {
        s_sql_gate = true;
        s_sql_open_cnt = 0u;
        s_sql_close_cnt = 0u;
    } else {
        bool raw = s_sql_forced || s_sql_level == 0u ||
                   s_rssi_pct >= (uint8_t)(5u + (uint16_t)s_sql_level * 5u);
        if (raw) {
            s_sql_close_cnt = 0u;
            if (!s_sql_gate) {
                if (s_sql_open_level == 0u || ++s_sql_open_cnt >= s_sql_open_level) {
                    s_sql_gate = true;
                    s_sql_open_cnt = 0u;
                }
            }
        } else {
            s_sql_open_cnt = 0u;
            if (s_sql_gate) {
                if (s_sql_close_level == 0u || ++s_sql_close_cnt >= s_sql_close_level) {
                    s_sql_gate = false;
                    s_sql_close_cnt = 0u;
                }
            }
        }
    }
    set_audio_pin(vfos[active_vfo].radio == DEV_SI || s_sql_gate);
}

void radio_audio(bool on)
{
    s_audio = on;
    apply_audio_pin();
}

void radio_force_audio(bool on)
{
    set_audio_pin(on);
}

bool radio_squelch_open(void)
{
    if (vfos[active_vfo].radio == DEV_SI) {
        return true;
    }
    if (s_sql_forced || s_sql_level == 0u) {
        return true;
    }
    return s_sql_gate;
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
    return s_conn_mode ? "A2" : "A1";
}

void radio_conn_next(void)
{
    s_conn_mode = (uint8_t)((s_conn_mode + 1u) % 2u);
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

/* ─── Параметры меню ─────────────────────────────────────────────── */

static char s_param_buf[8];

static char *put_u8(char *p, uint8_t value)
{
    if (value >= 100u) {
        *p++ = (char)('0' + value / 100u);
        value = (uint8_t)(value % 100u);
        *p++ = (char)('0' + value / 10u);
        *p++ = (char)('0' + value % 10u);
    } else if (value >= 10u) {
        *p++ = (char)('0' + value / 10u);
        *p++ = (char)('0' + value % 10u);
    } else {
        *p++ = (char)('0' + value);
    }
    *p = 0;
    return p;
}

static uint8_t step_index(uint32_t step)
{
    uint8_t best = 0u;
    uint32_t best_diff = 0xFFFFFFFFu;

    for (uint8_t i = 0u; i < STEP_COUNT; i++) {
        uint32_t diff = step > STEPS[i] ? step - STEPS[i] : STEPS[i] - step;
        if (!diff) {
            return i;
        }
        if (diff < best_diff) {
            best_diff = diff;
            best = i;
        }
    }
    return best;
}

const char *radio_step_name(void)
{
    return STEP_NAMES[step_index(vfos[active_vfo].step)];
}

void radio_step_adjust(int8_t dir)
{
    uint8_t idx = step_index(vfos[active_vfo].step);
    idx = (uint8_t)((idx + STEP_COUNT + (dir > 0 ? 1u : STEP_COUNT - 1u)) %
                    STEP_COUNT);
    vfos[active_vfo].step = STEPS[idx];
}

const char *radio_filter_name(void)
{
    switch (s_ant_mode) {
    case 1: return "VHF";
    case 2: return "UHF";
    case 3: return "HF";
    default: return "AUTO";
    }
}

void radio_filter_adjust(int8_t dir)
{
    /* Порядок пункта меню — как FILTER_NAMES в rt880-fw: AUTO/HF/VHF/UHF. */
    static const uint8_t order[4] = { 0u, 3u, 1u, 2u };
    uint8_t pos = 0u;

    for (uint8_t i = 0u; i < 4u; i++) {
        if (order[i] == s_ant_mode) {
            pos = i;
            break;
        }
    }
    pos = (uint8_t)((pos + 4u + (dir > 0 ? 1u : 3u)) % 4u);
    s_ant_mode = order[pos];
    apply_rf(vfos[active_vfo].f10);
}

const char *radio_receiver_name(void)
{
    Vfo *v = &vfos[active_vfo];
    if (!v->manual) {
        return "AUTO";
    }
    return v->radio == DEV_SI ? "SI" : "BK";
}

void radio_receiver_adjust(int8_t dir)
{
    (void)dir;
    radio_next_receiver();
}

void radio_mod_adjust(int8_t dir)
{
    Vfo *v = &vfos[active_vfo];
    uint8_t mod = (uint8_t)((v->mod + (MOD_WFM + 1u) +
                             (dir > 0 ? 1u : MOD_WFM)) %
                            (MOD_WFM + 1u));
    set_mod(v, mod);
    radio_apply();
}

const char *radio_bw_name(void)
{
    uint8_t bw = vfos[active_vfo].bw;
    return BW_NAMES[bw < BK_BW_COUNT ? bw : 0u];
}

void radio_bw_adjust(int8_t dir)
{
    Vfo *v = &vfos[active_vfo];
    v->chan_mode = 0u;
    v->bw = (uint8_t)((v->bw + BK_BW_COUNT +
                       (dir > 0 ? 1u : BK_BW_COUNT - 1u)) % BK_BW_COUNT);
    if (v->radio == DEV_BK) {
        bk_set_bw(v->bw);
    }
}

uint8_t radio_sql_level(void)
{
    return s_sql_level;
}

void radio_sql_adjust(int8_t dir)
{
    int level = (int)s_sql_level + (dir > 0 ? 1 : -1);
    if (level < 0) {
        level = 10;
    } else if (level > 10) {
        level = 0;
    }
    s_sql_level = (uint8_t)level;
}

const char *radio_gain_name(void)
{
    uint8_t index = bk_gain_index();
    if (!index) {
        return "AUTO";
    }
    char *p = s_param_buf;
    p = put_u8(p, bk_gain_db(index));
    *p++ = 'd';
    *p++ = 'B';
    *p = 0;
    return s_param_buf;
}

void radio_gain_adjust(int8_t dir)
{
    uint8_t index = bk_gain_index();
    index = (uint8_t)((index + BK_GAIN_COUNT +
                       (dir > 0 ? 1u : BK_GAIN_COUNT - 1u)) % BK_GAIN_COUNT);
    bk_set_gain(index);
    Vfo *v = &vfos[active_vfo];
    if (v->radio == DEV_BK) {
        if (v->mod == MOD_AM) {
            bk_set_am();
        } else {
            bk_set_fm();
        }
        bk_set_bw(v->bw);
    }
}

const char *radio_afc_name(void)
{
    char *p = s_param_buf;
    p = put_u8(p, bk_get_afc());
    *p = 0;
    return s_param_buf;
}

void radio_afc_adjust(int8_t dir)
{
    uint8_t level = bk_get_afc();
    level = (uint8_t)((level + (BK_AFC_MAX + 1u) +
                       (dir > 0 ? 1u : BK_AFC_MAX)) % (BK_AFC_MAX + 1u));
    bk_set_afc(level);
}

uint8_t radio_sql_open_level(void) { return s_sql_open_level; }
void radio_sql_open_adjust(int8_t dir)
{
    int v = (int)s_sql_open_level + (dir > 0 ? 1 : -1);
    if (v < 0) v = 8;
    if (v > 8) v = 0;
    s_sql_open_level = (uint8_t)v;
    s_sql_open_cnt = 0u;
}

uint8_t radio_sql_close_level(void) { return s_sql_close_level; }
void radio_sql_close_adjust(int8_t dir)
{
    int v = (int)s_sql_close_level + (dir > 0 ? 1 : -1);
    if (v < 0) v = 4;
    if (v > 4) v = 0;
    s_sql_close_level = (uint8_t)v;
    s_sql_close_cnt = 0u;
}

const char *radio_bound_name(void) { return s_bound_280 ? "280" : "240"; }
void radio_bound_adjust(int8_t dir)
{
    (void)dir;
    s_bound_280 = !s_bound_280;
    apply_rf(vfos[active_vfo].f10);
}

uint8_t radio_deviation(void) { return s_deviation; }
void radio_deviation_adjust(int8_t dir)
{
    int v = (int)s_deviation + (dir > 0 ? 5 : -5);
    if (v < 10) v = 256;
    if (v > 256) v = 10;
    s_deviation = (uint8_t)v;
}

uint8_t radio_mic(void) { return s_mic; }
void radio_mic_adjust(int8_t dir)
{
    int v = (int)s_mic + (dir > 0 ? 2 : -2);
    if (v < 0) v = 32;
    if (v > 32) v = 0;
    s_mic = (uint8_t)v;
}

void radio_apply_af_eq(void)
{
    bk_apply_af_eq_rx(settings_eq(0u), settings_eq(1u));
}
