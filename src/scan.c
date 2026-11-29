#include "bands.h"
#include "bk4819.h"
#include "hal.h"
#include "loot.h"
#include "radio.h"
#include "scan.h"

/* Сканер по логике s0v4/rt880-fw: произвольные границы (400–470 МГц по
 * умолчанию), быстрый проход на короткой выдержке, адаптивный шумовой пол
 * по закрытым замерам, подтверждение кандидата окном назад на длинной
 * выдержке, HOLD со звуком и Stay time после закрытия. Только BK4819. */

#define SCAN_HOLD_POLL_MS 50u
#define SQL_MARGIN 10u /* ~5 дБ над шумом (RSSI: 2 ед. = 1 дБ) */
#define SQL_HYST 4u
/* Кандидат подтверждаем локальным окном назад: RSSI-фильтр BK «тянет» пик
 * на 1-6 шагов вперёд. Пик в окне должен быть заметно выше второго
 * максимума — абсолютный порог не годится, шкалы короткой и длинной
 * выдержки разные. */
#define SQL_PEAK_MARGIN 16u
#define RSSI_LAG_US 1500u
#define CONFIRM_DWELL_US 2500u
#define CONFIRM_MAX_BINS 12u
/* Первые шаги после смены диапазона — только калибровка шума. */
#define WARM_STEPS 16u

#define SCAN_BK_MIN 1800000u
#define SCAN_BK_MAX 134000000u
#define SCAN_DEF_START 40000000u /* 400 МГц */
#define SCAN_DEF_END 47000000u   /* 470 МГц */

#define STEPS_COUNT 15u
static const uint32_t STEPS[STEPS_COUNT] = {
    2u, 5u, 50u, 100u, 250u, 500u, 625u, 833u,
    900u, 1000u, 1250u, 2500u, 5000u, 10000u, 50000u,
};
static const char *const STEP_NAMES[STEPS_COUNT] = {
    "20Hz", "50Hz", "500Hz", "1k",  "2.5k", "5k",   "6.25k", "8.33k",
    "9k",   "10k",  "12.5k", "25k", "50k",  "100k", "500k",
};
#define TIMEOUT_COUNT 13u
static const char *const TIMEOUT_NAMES[TIMEOUT_COUNT] = {
    "0",   "100ms", "250ms", "500ms", "1s",  "2s", "5s",
    "10s", "30s",   "1m",    "2m",    "5m",  "None",
};
static const uint32_t TIMEOUT_MS[TIMEOUT_COUNT] = {
    0u, 100u, 250u, 500u, 1000u, 2000u, 5000u,
    10000u, 30000u, 60000u, 120000u, 300000u, 0xFFFFFFFFu,
};

static ScanState s_state;
static uint32_t s_start = SCAN_DEF_START;
static uint32_t s_end = SCAN_DEF_END;
static uint32_t s_step = 2500u;
static uint8_t s_step_idx = 11u;
static uint8_t s_stay_idx = 5u;   /* 2 s */
static uint8_t s_listen_idx = 12u; /* None */
static uint8_t s_scan_mode;        /* 0 CO, 1 TO, 2 SE */
static uint8_t s_auto_black;       /* 0 = Off, иначе порог hits */
static bool s_use_lists = true;
static bool s_skip_garbage = true;
static uint32_t s_hold_start;
static uint16_t s_dwell_us = 1800u;
static uint32_t s_lo;
static uint32_t s_hi;
static uint32_t s_cur;
static uint16_t s_floor;
static uint16_t s_peak;
static uint16_t s_hold_thr;
static bool s_listening;
static uint32_t s_closed_at;
static uint8_t s_warm;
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

static void tune_freq(uint32_t f)
{
    radio_scan_tune(f);
}

static void tune_here(void)
{
    tune_freq(s_cur);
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
    loot_standby();
    set_bounds();
    s_cur = s_lo;
    s_floor = 0u;
    s_peak = 0u;
    s_hold_thr = 0u;
    s_listening = false;
    s_closed_at = 0u;
    s_warm = WARM_STEPS;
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
    radio_set_mod(MOD_FM);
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
            radio_set_mod(b->mod);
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
    loot_standby();
    restore_vfo(false);
}

void scan_capture(void)
{
    if (s_state == SCAN_OFF) {
        return;
    }
    s_state = SCAN_OFF;
    s_editing = false;
    loot_standby();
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
              DEV_BK, flags);
    loot_standby();
    s_listening = false;
    s_state = SCAN_RUN;
    s_closed_at = 0u;
    radio_audio(false);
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

const char *scan_step_name(void)
{
    return STEP_NAMES[s_step_idx];
}

uint32_t scan_stay_ms(void)
{
    return TIMEOUT_MS[s_stay_idx];
}

void scan_stay_adjust(int dir)
{
    if (dir > 0) {
        s_stay_idx = (uint8_t)((s_stay_idx + 1u) % TIMEOUT_COUNT);
    } else {
        s_stay_idx = (uint8_t)((s_stay_idx + TIMEOUT_COUNT - 1u) % TIMEOUT_COUNT);
    }
}

uint32_t scan_listen_ms(void)
{
    return TIMEOUT_MS[s_listen_idx];
}

const char *scan_stay_name(void)
{
    return TIMEOUT_NAMES[s_stay_idx];
}

const char *scan_listen_name(void)
{
    return TIMEOUT_NAMES[s_listen_idx];
}

void scan_listen_adjust(int dir)
{
    if (dir > 0) {
        s_listen_idx = (uint8_t)((s_listen_idx + 1u) % TIMEOUT_COUNT);
    } else {
        s_listen_idx = (uint8_t)((s_listen_idx + TIMEOUT_COUNT - 1u) %
                                 TIMEOUT_COUNT);
    }
}

uint8_t scan_mode(void)
{
    return s_scan_mode;
}

const char *scan_mode_name(void)
{
    static const char *const names[3] = { "CO", "TO", "SE" };
    return names[s_scan_mode];
}

void scan_mode_adjust(int dir)
{
    s_scan_mode = (uint8_t)((s_scan_mode + 3u + (dir > 0 ? 1u : 2u)) % 3u);
}

uint8_t scan_auto_blacklist(void)
{
    return s_auto_black;
}

void scan_auto_blacklist_adjust(int dir)
{
    int v = (int)s_auto_black + (dir > 0 ? 1 : -1);
    if (v < 0) {
        v = 10;
    } else if (v > 10) {
        v = 0;
    }
    s_auto_black = (uint8_t)v;
}

bool scan_use_lists(void)
{
    return s_use_lists;
}

void scan_use_lists_adjust(int dir)
{
    (void)dir;
    s_use_lists = !s_use_lists;
}

bool scan_skip_garbage(void)
{
    return s_skip_garbage;
}

void scan_skip_garbage_adjust(int dir)
{
    (void)dir;
    s_skip_garbage = !s_skip_garbage;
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

    /* Listen t/o: TO завершает удержание по времени, SE держит до
     * вмешательства оператора, CO — по закрытию сигнала. */
    if (open && s_scan_mode == 1u) {
        uint32_t limit = TIMEOUT_MS[s_listen_idx];
        if (limit != 0xFFFFFFFFu && limit &&
            (uint32_t)(now - s_hold_start) >= limit) {
            s_listening = false;
            s_state = SCAN_RUN;
            radio_audio(false);
            advance();
            s_next = now;
            return;
        }
    }

    if (open) {
        int idx = band_find(s_cur);
        LootEntry *e = loot_hit(s_cur, MOD_FM,
                                idx >= 0 ? (uint8_t)idx : vfos[active_vfo].band,
                                DEV_BK, rssi);
        if (s_auto_black && e && e->hits >= s_auto_black &&
            !(e->flags & (LOOT_BLACK | LOOT_WHITE))) {
            e->flags |= LOOT_BLACK;
        }
        s_closed_at = 0u;
        radio_audio(true);
        s_next = now + SCAN_HOLD_POLL_MS;
        return;
    }

    if (s_scan_mode == 2u) {
        /* SE: остаёмся на найденной частоте, пока не вмешается оператор. */
        s_closed_at = 0u;
        radio_audio(false);
        loot_standby();
        s_next = now + SCAN_HOLD_POLL_MS;
        return;
    }

    if (!s_closed_at) {
        s_closed_at = now ? now : 1u;
        radio_audio(false);
        loot_standby();
    }
    uint32_t stay = TIMEOUT_MS[s_stay_idx];
    if (stay != 0xFFFFFFFFu &&
        (uint32_t)(now - s_closed_at) >= stay) {
        s_closed_at = 0u;
        s_listening = false;
        s_state = SCAN_RUN;
        advance();
        s_next = now;
    } else {
        s_next = now + SCAN_HOLD_POLL_MS;
    }
}

/* Локальная проверка кандидата: сигнал из быстрого прохода мог «уехать»
 * на несколько шагов вперёд из-за инерции RSSI. Смотрим окно назад от
 * текущей частоты с длинной выдержкой и берём настоящий пик. */
static bool confirm_hit(uint32_t *best_f, uint16_t *best_rssi)
{
    uint16_t dwell = s_dwell_us;
    uint8_t back = (uint8_t)((RSSI_LAG_US + dwell - 1u) / dwell + 2u);
    if (back > CONFIRM_MAX_BINS) {
        back = CONFIRM_MAX_BINS;
    }

    uint16_t best = 0u;
    uint16_t second = 0u;
    uint16_t n = 0u;
    uint32_t best_freq = s_cur;

    for (int8_t i = (int8_t)back; i >= 0; i--) {
        uint32_t f = s_cur - (uint32_t)i * s_step;
        if (f < s_lo) {
            continue;
        }
        tune_freq(f);
        delay_us(CONFIRM_DWELL_US);
        uint16_t r = radio_rssi_raw();
        n++;
        if (r > best) {
            second = best;
            best = r;
            best_freq = f;
        } else if (r > second) {
            second = r;
        }
    }

    *best_f = best_freq;
    *best_rssi = best;
    if (n < 3u) {
        return false;
    }
    return best >= (uint16_t)(second + SQL_PEAK_MARGIN);
}

static void run_tick(void)
{
    uint16_t rssi = radio_rssi_raw();
    if (rssi > s_peak) {
        s_peak = rssi;
    }

    /* После смены диапазона (470→400) первые замеры занижены: калибруем
     * шум быстрым усреднением, не ища сигнал. */
    if (s_warm) {
        s_warm--;
        s_floor = s_floor ? (uint16_t)(((uint32_t)s_floor * 3u + rssi + 2u) / 4u)
                          : rssi;
        advance();
        return;
    }

    if (!s_floor) {
        s_floor = rssi;
    }
    uint16_t thr = (uint16_t)(s_floor + SQL_MARGIN);

    bool open = rssi >= thr;
    /* Поражённые частоты: гармоники ПЧ (13 МГц) и сетка 65 кГц — как в
     * rt880/s0v4 (SET_SKIPGARBAGEFREQUENCIES). */
    if (s_skip_garbage &&
        (s_cur % 1300000u == 0u || s_cur % 6500u == 0u)) {
        open = false;
    }
    /* Чёрный и белый список: в обычном скане обе записи пропускаем. */
    bool skipped = false;
    if (open && s_use_lists && loot_skip(s_cur, s_step / 2u)) {
        open = false;
        skipped = true;
    }

    uint16_t hit_rssi = rssi;
    if (open) {
        uint32_t best_f;
        uint16_t best_rssi;
        open = confirm_hit(&best_f, &best_rssi);
        if (open) {
            s_cur = best_f;
            hit_rssi = best_rssi;
            s_hold_thr = best_rssi > 2u * SQL_HYST
                             ? (uint16_t)(best_rssi - 2u * SQL_HYST)
                             : best_rssi;
            tune_here(); /* слушаем уже точную частоту */
            if (s_use_lists && loot_skip(s_cur, s_step / 2u)) {
                open = false;
                skipped = true;
            }
        } else if (s_floor < 0xFFF0u) {
            s_floor++; /* ложное срабатывание — порог выше */
        }
    }

    /* Шумовой пол учим только по закрытым замерам: сигнал не должен
     * подтягивать порог вверх. */
    if (!open && !skipped) {
        s_floor = (uint16_t)(((uint32_t)s_floor * 15u + rssi + 8u) / 16u);
    }

    uint32_t now = millis();
    if (open) {
        s_listening = true;
        s_closed_at = 0u;
        s_state = SCAN_HOLD;
        s_hold_start = now;
        radio_audio(true);
        int idx = band_find(s_cur);
        LootEntry *e = loot_hit(s_cur, MOD_FM,
                                idx >= 0 ? (uint8_t)idx : vfos[active_vfo].band,
                                DEV_BK, hit_rssi);
        if (s_auto_black && e && e->hits >= s_auto_black &&
            !(e->flags & (LOOT_BLACK | LOOT_WHITE))) {
            e->flags |= LOOT_BLACK;
        }
        s_next = now + SCAN_HOLD_POLL_MS;
    } else {
        advance();
    }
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
