#include "bands.h"
#include "bk4819.h"
#include "hal.h"
#include "loot.h"
#include "radio.h"
#include "scan.h"

/* Сканер по логике s0v4: произвольные границы (400–470 МГц по умолчанию),
 * адаптивный порог sqLevel как в stock, подтверждение кандидата паузой
 * SQL_DELAY и повторным замером по шумовому полу, HOLD со звуком и Stay
 * time после закрытия. Только BK4819. */

#define SCAN_STAY_MS 2000u
#define SCAN_HOLD_POLL_MS 50u
#define SCAN_SQL_DELAY_MS 55u /* SQL_DELAY из stock */
#define SQL_MARGIN 10u
#define SQL_HYST 4u
#define SQL_NOISE_MAX 46u /* штатный шумодав: noise <= 46 */
/* Быстрый отсев явного шума: не ждём все 55 мс на каждом всплеске. */
#define SQL_NOISE_HARD 64u
#define SQL_NOISE_PRESETTLE_MS 15u

#define SCAN_BK_MIN 1800000u
#define SCAN_BK_MAX 134000000u
#define SCAN_DEF_START 40000000u /* 400 МГц */
#define SCAN_DEF_END 47000000u   /* 470 МГц */

#define STEPS_COUNT 15u
static const uint32_t STEPS[STEPS_COUNT] = {
    2u, 5u, 50u, 100u, 250u, 500u, 625u, 833u,
    900u, 1000u, 1250u, 2500u, 5000u, 10000u, 50000u,
};

static ScanState s_state;
static uint32_t s_start = SCAN_DEF_START;
static uint32_t s_end = SCAN_DEF_END;
static uint32_t s_step = 2500u;
static uint8_t s_step_idx = 11u;
static uint16_t s_dwell_us = 1800u;
static uint32_t s_lo;
static uint32_t s_hi;
static uint32_t s_cur;
static uint16_t s_floor;
static uint16_t s_sql;
static uint16_t s_peak;
static uint16_t s_hold_thr;
static bool s_listening;
static uint32_t s_closed_at;
static uint8_t s_steps_passed;
static bool s_was_thinking;
static bool s_editing;
static uint32_t s_next;
static uint32_t s_cps_t0;
static uint16_t s_cps_steps;
static uint16_t s_cps;
static Vfo s_saved;
static bool s_saved_valid;

static void advance(void);

static uint32_t clamp_bk(uint32_t f)
{
    return f < SCAN_BK_MIN ? SCAN_BK_MIN : (f > SCAN_BK_MAX ? SCAN_BK_MAX : f);
}

static uint8_t raw_pct(uint16_t raw)
{
    int32_t dbm = (int32_t)(raw >> 1) - 160;
    int32_t pct = (dbm + 120) * 100 / 80;
    return (uint8_t)(pct < 0 ? 0 : (pct > 100 ? 100 : pct));
}

static void set_bounds(void)
{
    s_lo = clamp_bk(s_start);
    s_hi = clamp_bk(s_end);
    if (s_hi <= s_lo) {
        s_hi = s_lo + s_step;
        if (s_hi > SCAN_BK_MAX) {
            s_hi = SCAN_BK_MAX;
        }
    }
}

static void tune_here(void)
{
    radio_scan_tune(s_cur);
}

static void cps_tick(void)
{
    uint32_t now = millis();
    uint32_t dt = now - s_cps_t0;

    s_cps_steps++;
    if (dt >= 500u) {
        s_cps = (uint16_t)((uint32_t)s_cps_steps * 1000u / dt);
        s_cps_steps = 0u;
        s_cps_t0 = now;
    }
}

static void scan_reset(void)
{
    set_bounds();
    s_cur = s_lo;
    s_floor = 0u;
    s_sql = 0u;
    s_peak = 0u;
    s_hold_thr = 0u;
    s_listening = false;
    s_closed_at = 0u;
    s_steps_passed = 0u;
    s_was_thinking = false;
    s_state = SCAN_RUN;
    s_next = millis();
    s_cps = 0u;
    s_cps_steps = 0u;
    s_cps_t0 = s_next;
    radio_audio(false);
    tune_here();
    delay_ms(20);
    (void)radio_rssi_raw(); /* начальное значение для UI из кэша radio */
}

bool scan_start(void)
{
    Vfo *v = &vfos[active_vfo];

    if (s_end < SCAN_BK_MIN || s_start > SCAN_BK_MAX) {
        return false;
    }

    s_saved = *v;
    s_saved_valid = true;

    v->radio = DEV_BK;
    v->manual = 1u;
    v->mod = MOD_FM;
    v->f10 = clamp_bk(s_start);

    radio_audio(false);
    radio_apply();
    scan_reset();
    return true;
}

static void restore_vfo(bool keep_freq)
{
    uint32_t f = s_cur;

    if (s_saved_valid) {
        vfos[active_vfo] = s_saved;
        s_saved_valid = false;
    }

    if (keep_freq) {
        Vfo *v = &vfos[active_vfo];
        int idx = band_find(f);
        if (idx >= 0) {
            const Band *b = band_at((uint8_t)idx);
            v->band = (uint8_t)idx;
            v->mod = b->mod;
            v->step = b->step;
        }
        v->f10 = f;
        v->manual = 0u;
    }

    radio_audio(true);
    radio_apply();
}

void scan_stop(void)
{
    if (s_state == SCAN_OFF) {
        return;
    }
    s_state = SCAN_OFF;
    s_editing = false;
    restore_vfo(false);
}

void scan_capture(void)
{
    if (s_state == SCAN_OFF) {
        return;
    }
    s_state = SCAN_OFF;
    s_editing = false;
    restore_vfo(true);
}

bool scan_active(void)
{
    return s_state != SCAN_OFF;
}

ScanState scan_state(void)
{
    return s_state;
}

uint32_t scan_freq(void)
{
    return s_cur;
}

uint32_t scan_range_start(void)
{
    return s_start;
}

uint32_t scan_range_end(void)
{
    return s_end;
}

uint32_t scan_step(void)
{
    return s_step;
}

uint16_t scan_delay_us(void)
{
    return s_dwell_us;
}

uint16_t scan_cps(void)
{
    return s_cps;
}

int16_t scan_floor_dbm(void)
{
    return (int16_t)((s_floor >> 1) - 160);
}

int16_t scan_thr_dbm(void)
{
    return (int16_t)(((s_floor + SQL_MARGIN) >> 1) - 160);
}

int16_t scan_peak_dbm(void)
{
    return s_peak ? (int16_t)((s_peak >> 1) - 160) : -160;
}

void scan_begin_edit(void)
{
    if (s_state == SCAN_OFF) {
        return;
    }
    s_editing = true;
    radio_audio(false);
}

void scan_edit_set_start(uint32_t f10)
{
    s_start = clamp_bk(f10);
}

void scan_edit_set_end(uint32_t f10)
{
    s_end = clamp_bk(f10);
    if (s_end <= s_start) {
        s_start = s_end > s_step ? s_end - s_step : SCAN_BK_MIN;
    }
    s_editing = false;
    scan_reset();
}

void scan_edit_cancel(void)
{
    if (!s_editing) {
        return;
    }
    s_editing = false;
    scan_reset();
}

void scan_step_adjust(int dir)
{
    if (dir > 0) {
        s_step_idx = (uint8_t)((s_step_idx + 1u) % STEPS_COUNT);
    } else {
        s_step_idx = (uint8_t)((s_step_idx + STEPS_COUNT - 1u) % STEPS_COUNT);
    }
    s_step = STEPS[s_step_idx];
    if (s_state != SCAN_OFF && !s_editing) {
        scan_reset();
    }
}

void scan_skip_current(uint8_t flags)
{
    if (s_state == SCAN_OFF) {
        return;
    }
    int idx = band_find(s_cur);
    loot_mark(s_cur, MOD_FM, idx >= 0 ? (uint8_t)idx : vfos[active_vfo].band,
              flags);
    s_listening = false;
    s_state = SCAN_RUN;
    s_closed_at = 0u;
    radio_audio(false);
    s_sql = s_floor ? s_floor : s_sql;
    advance();
    s_next = millis();
}

void scan_delay_adjust(int dir)
{
    int32_t v = (int32_t)s_dwell_us + (dir > 0 ? 100 : -100);
    if (v < 100) {
        v = 10000;
    }
    if (v > 10000) {
        v = 100;
    }
    s_dwell_us = (uint16_t)v;
}

static void advance(void)
{
    bool wrapped = false;

    if (s_cur > s_hi - s_step) {
        s_cur = s_lo;
        wrapped = true;
        s_peak = 0u;
    } else {
        s_cur += s_step;
    }
    tune_here();
    if (wrapped) {
        delay_ms(20); /* после скачка 470→400 тракт выходит на режим */
    }
    delay_us(s_dwell_us);
    cps_tick();
}

static void hold_tick(uint32_t now)
{
    if ((uint32_t)(now - s_cps_t0) >= 1000u) {
        s_cps = 0u;
        s_cps_steps = 0u;
        s_cps_t0 = now;
    }

    uint16_t rssi = radio_rssi_raw();
    bool open = (uint16_t)(rssi + SQL_HYST) >= s_hold_thr;

    if (open) {
        s_closed_at = 0u;
        radio_audio(true);
        s_next = now + SCAN_HOLD_POLL_MS;
        return;
    }

    if (!s_closed_at) {
        s_closed_at = now ? now : 1u;
        radio_audio(false);
    }
    if ((uint32_t)(now - s_closed_at) >= SCAN_STAY_MS) {
        s_closed_at = 0u;
        s_listening = false;
        s_state = SCAN_RUN;
        /* Как в stock: после закрытия порог снова по шумовому полу. */
        s_sql = s_floor ? s_floor : s_sql;
        advance();
        s_next = now;
    } else {
        s_next = now + SCAN_HOLD_POLL_MS;
    }
}

static void run_tick(void)
{
    uint16_t rssi = radio_rssi_raw();
    if (rssi > s_peak) {
        s_peak = rssi;
    }

    /* Шумовой пол — EMA (как Std истории в stock, но без массива). */
    if (!s_floor) {
        s_floor = rssi;
    } else {
        s_floor = (uint16_t)(((uint32_t)s_floor * 15u + rssi + 8u) / 16u);
    }

    /* sqLevel из s0v4: старт от первого замера, вниз — при падении на 25%. */
    if (!s_sql && rssi) {
        s_sql = (uint16_t)(rssi - 1u);
    }
    if (s_sql > rssi) {
        uint16_t avg = (uint16_t)((s_sql + rssi) / 2u);
        if (avg) {
            uint16_t perc = (uint16_t)((uint32_t)(s_sql - rssi) * 100u / avg);
            if (perc >= 25u) {
                s_sql = (uint16_t)(rssi - 1u);
            }
        }
    }

    bool open = s_sql && rssi >= s_sql;
    /* Поражённые частоты: гармоники ПЧ (13 МГц) и сетка 65 кГц — как в
     * rt880/s0v4 (SET_SKIPGARBAGEFREQUENCIES). */
    if (s_cur % 1300000u == 0u || s_cur % 6500u == 0u) {
        open = false;
    }
    /* Чёрный и белый список: в обычном скане обе записи пропускаем. */
    if (open && loot_skip(s_cur, s_step / 2u)) {
        open = false;
    }

    /* Кандидат подтверждаем паузой SQL_DELAY на той же частоте и повторным
     * замером: порог остановки — шумовой пол + SQL_MARGIN (5 дБ).
     * Шумодав (REG65) — доппроверка только после превышения уровня.
     * Явный шум отсекаем после короткой паузы, не тратя все 55 мс. */
    if (open && !s_listening) {
        s_was_thinking = true;
        delay_ms(SQL_NOISE_PRESETTLE_MS);
        if (bk_noise() <= SQL_NOISE_HARD) {
            delay_ms(SCAN_SQL_DELAY_MS - SQL_NOISE_PRESETTLE_MS);
            uint16_t r2 = radio_rssi_raw();
            uint16_t thr = (uint16_t)(s_floor + SQL_MARGIN);
            if (r2 >= thr && bk_noise() <= SQL_NOISE_MAX) {
                int idx = band_find(s_cur);
                s_hold_thr = r2 > (uint16_t)(thr + SQL_HYST)
                                 ? (uint16_t)(r2 - SQL_HYST)
                                 : thr;
                s_listening = true;
                s_closed_at = 0u;
                s_state = SCAN_HOLD;
                radio_audio(true);
                loot_add(s_cur, MOD_FM,
                         idx >= 0 ? (uint8_t)idx : vfos[active_vfo].band,
                         raw_pct(r2));
                s_next = millis() + SCAN_HOLD_POLL_MS;
                return;
            }
        }
        if (s_sql < 0xFFF0u) {
            s_sql++;
        }
    }

    if (++s_steps_passed > 64u) {
        s_steps_passed = 0u;
        if (!s_was_thinking && s_sql) {
            s_sql--;
        }
        s_was_thinking = false;
    }

    advance();
}

void scan_update(void)
{
    if (s_state == SCAN_OFF || s_editing) {
        return;
    }

    uint32_t now = millis();
    if ((int32_t)(now - s_next) < 0) {
        return;
    }

    if (s_listening) {
        hold_tick(now);
        return;
    }

    /* Несколько шагов за вызов: иначе пауза главного цикла (5 мс) съедает
     * больше времени, чем сама выдержка на частоте. */
    uint32_t start = millis();
    for (uint8_t i = 0u; i < 8u && s_state == SCAN_RUN; i++) {
        if ((uint32_t)(millis() - start) >= 20u) {
            break;
        }
        run_tick();
    }
    s_next = millis() + 1u;
}
