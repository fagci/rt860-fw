#include "bands.h"
#include "bk4819.h"
#include "hal.h"
#include "led.h"
#include "radio.h"
#include "si4732.h"
#include "w25q.h"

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
static uint8_t s_conn_mode; /* 0 A1 (левый/основной), 1 A2 (средний/КВ) */
static bool s_audio;
static bool s_sql_forced;
static uint8_t s_rssi_pct;
static int16_t s_rssi_dbm;
static bool s_rssi_valid;
static bool s_tx;
static bool s_tx_low;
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

/* ─── Передача ──────────────────────────────────────────────────── */

#define TX_TOT_MS 60000u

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
    if (v->radio != DEV_BK || v->mod != MOD_FM) {
        return false;
    }
    uint16_t dev;
    uint8_t power;
    tx_read_cal(v->f10, &dev, &power);

    s_tx = true;
    s_tx_start = millis();
    set_audio_pin(false); /* динамик и зелёный LED гасим, s_audio не трогаем */
    /* Передаём в тот же разъём, что слушаем: A1 — 0x20, A2 — 0x04. */
    uint16_t conn = s_conn_mode ? BK_CONN_B : BK_CONN_A;
    bk_tune(v->f10);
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
    return s_tx && (uint32_t)(millis() - s_tx_start) >= TX_TOT_MS;
}

void radio_tx_power_toggle(void)
{
    s_tx_low = !s_tx_low;
}

bool radio_tx_power_low(void)
{
    return s_tx_low;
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
    if (s_tx) {
        return; /* RSSI/шумодав во время передачи не трогаем */
    }
    (void)radio_rssi();
    if (!s_audio) {
        return;
    }
    /* У SI4732 шумодава нет — звук всегда открыт (как в rt880-fw). */
    set_audio_pin(vfos[active_vfo].radio == DEV_SI || radio_squelch_open());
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
