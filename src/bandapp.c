#include "bandapp.h"
#include "bands.h"
#include "bk4819.h"
#include "hal.h"
#include "radio.h"
#include "si4732.h"

/* BAND — экран SI4732 как в rt880-fw (VFO → длинный 0): шкала выбранной
 * полосы плана, скан по SNR, засечки найденных станций. Работает только
 * на SI4732: вещательные КВ/СВ/ДВ, любительские SSB и FM 64–108 МГц. */

#define BA_SETTLE_MS 40u
#define BA_SNR_THR 6u
#define BA_SNR_MAX 30u
#define BA_MARK_MAX 48u
#define BA_SI_MIN 15300u       /* 153 кГц */
#define BA_SI_AM_MAX 3000000u  /* 30 МГц */
#define BA_SI_FM_MIN 6400000u  /* 64 МГц */
#define BA_SI_FM_MAX 10800000u /* 108 МГц */

typedef struct {
    uint32_t start;
    uint32_t end;
    uint32_t step;
} BaRange;

static bool s_active;
static uint8_t s_band;
static BaRange s_range;
static uint32_t s_cur;
static uint32_t s_return_f;
static uint32_t s_next;
static bool s_scanning;
static bool s_warm;
static uint16_t s_chan;
static uint16_t s_chans;
static uint16_t s_done;
static int16_t s_cand;
static uint16_t s_cand_last;
static uint8_t s_rssi;
static uint8_t s_snr;
static BandMark s_marks[BA_MARK_MAX];
static uint16_t s_count;
static uint16_t s_sel;
static Vfo s_saved;
static bool s_saved_valid;

static bool si_covers(uint32_t f10)
{
    return (f10 >= BA_SI_MIN && f10 <= BA_SI_AM_MAX) ||
           (f10 >= BA_SI_FM_MIN && f10 <= BA_SI_FM_MAX);
}

static SiMode mode_of(uint8_t mod)
{
    switch (mod) {
    case MOD_AM: return SI_MODE_AM;
    case MOD_LSB: return SI_MODE_LSB;
    case MOD_USB: return SI_MODE_USB;
    default: return SI_MODE_FM;
    }
}

static bool apply_mode(void)
{
    SiMode sm = mode_of(vfos[active_vfo].mod);
    if (!si_acquire(sm)) {
        return false;
    }
    if (sm != SI_MODE_FM) {
        /* АРУ включена: без неё SNR/RSSI каналов несравнимы. */
        si_set_agc(false, 0u);
    }
    return true;
}

static void set_audio(bool on)
{
    radio_audio(on);
}

static void tune(uint32_t f)
{
    Vfo *v = &vfos[active_vfo];
    v->f10 = f;
    s_cur = f;
    si_tune(f, mode_of(v->mod));
}

/* Скан шагает быстрее точной настройки SSB: без FAST чип не успевает
 * встать на частоту за выдержку канала, и RSQ читается от прошлой. */
static void tune_scan(uint32_t f)
{
    Vfo *v = &vfos[active_vfo];
    v->f10 = f;
    s_cur = f;
    si_tune_fast(f, mode_of(v->mod));
}

static bool band_ok(uint8_t idx)
{
    const Band *b = band_at(idx);
    return b->selectable && si_covers(b->start) && si_covers(b->end);
}

static uint8_t find_default_band(void)
{
    int idx = band_find(940000u); /* 31m */
    if (idx >= 0) {
        return (uint8_t)idx;
    }
    for (uint8_t i = 0; i < bands_count(); i++) {
        if (band_ok(i)) {
            return i;
        }
    }
    return 0u;
}

static void set_range(void)
{
    const Band *b = band_at(s_band);
    s_range.start = b->start;
    s_range.end = b->end;
    s_range.step = b->step ? b->step : 500u;
    uint32_t n = (s_range.end - s_range.start + s_range.step - 1u) /
                 s_range.step;
    s_chans = (uint16_t)(n ? (n > 0xFFFFu ? 0xFFFFu : n) : 1u);
}

static void select_band(uint8_t idx)
{
    Vfo *v = &vfos[active_vfo];
    const Band *b = band_at(idx);

    s_band = idx;
    v->band = idx;
    radio_set_mod(b->mod);
    v->step = b->step;
    v->f10 = b->start;
    set_range();
}

static void scan_finish(void)
{
    s_scanning = false;
    s_cand = -1;
    if (s_count) {
        s_sel = 0u;
        tune(s_marks[0].f10);
        s_snr = s_marks[0].snr;
        set_audio(true);
    } else {
        tune(s_return_f);
        set_audio(false);
    }
}

static void rescan_from(uint32_t return_f);

static void scan_start(void)
{
    rescan_from(s_cur);
}

static void rescan_from(uint32_t return_f)
{
    set_audio(false);
    s_return_f = return_f;
    s_count = 0u;
    s_sel = 0u;
    s_cand = -1;
    s_cand_last = 0u;
    s_done = 0u;
    s_chan = 0u;
    s_rssi = 0u;
    s_snr = 0u;
    s_scanning = true;
    s_warm = true;
    tune_scan(s_range.start);
    s_next = millis() + BA_SETTLE_MS;
}

bool bandapp_start(void)
{
    Vfo *v = &vfos[active_vfo];
    uint8_t band = find_default_band();
    uint32_t saved_f = v->f10;

    if (!si_present()) {
        return false;
    }

    int idx = band_find(saved_f);
    if (idx >= 0 && band_ok((uint8_t)idx)) {
        band = (uint8_t)idx;
    }

    s_saved = *v;
    s_saved_valid = true;

    v->radio = DEV_SI;
    v->manual = 1u;

    bk_idle();
    set_audio(false);

    select_band(band);
    if (!apply_mode()) {
        vfos[active_vfo] = s_saved;
        s_saved_valid = false;
        set_audio(true);
        radio_apply();
        return false;
    }

    s_active = true;
    uint32_t f = s_range.start;
    if (saved_f >= s_range.start && saved_f <= s_range.end) {
        f = saved_f;
    }
    tune(f);
    rescan_from(f);
    return true;
}

void bandapp_stop(bool keep_freq)
{
    if (!s_active) {
        return;
    }
    s_active = false;
    s_scanning = false;
    set_audio(false);

    if (s_saved_valid) {
        vfos[active_vfo] = s_saved;
        s_saved_valid = false;
    }

    if (keep_freq) {
        Vfo *v = &vfos[active_vfo];
        int idx = band_find(s_cur);
        if (idx >= 0) {
            const Band *b = band_at((uint8_t)idx);
            v->band = (uint8_t)idx;
            radio_set_mod(b->mod);
            v->step = b->step;
        }
        v->f10 = s_cur;
        v->manual = 0u;
    }

    set_audio(true);
    radio_apply();
}

bool bandapp_active(void)
{
    return s_active;
}

uint32_t bandapp_freq(void)
{
    return s_cur;
}

const char *bandapp_name(void)
{
    return band_at(s_band)->name;
}

uint32_t bandapp_start_f(void)
{
    return s_range.start;
}

uint32_t bandapp_end_f(void)
{
    return s_range.end;
}

uint8_t bandapp_rssi(void)
{
    return s_rssi;
}

uint8_t bandapp_snr(void)
{
    return s_snr;
}

bool bandapp_scanning(void)
{
    return s_scanning;
}

uint16_t bandapp_found(void)
{
    return s_count;
}

uint16_t bandapp_scan_percent(void)
{
    if (!s_scanning || !s_chans) {
        return s_scanning ? 0u : 100u;
    }
    return (uint16_t)(((uint32_t)s_done * 100u) / s_chans);
}

const BandMark *bandapp_at(uint16_t index)
{
    if (index >= s_count) {
        return &s_marks[0];
    }
    return &s_marks[index];
}

void bandapp_rescan(void)
{
    if (!s_active) {
        return;
    }
    scan_start();
}

static void add_mark(uint32_t f, uint8_t snr)
{
    if (s_count >= BA_MARK_MAX) {
        return;
    }
    s_marks[s_count].f10 = f;
    s_marks[s_count].snr = snr;
    s_count++;
}

static void scan_tick(void)
{
    uint8_t rssi = 0u;
    uint8_t snr = 0u;

    if (s_warm) {
        /* Первый RSQ после входа/смены полосы может отдавать прежнюю
         * частоту — читаем вхолостую и ждём ещё один интервал. */
        s_warm = false;
        si_rssi_snr(mode_of(vfos[active_vfo].mod), &rssi, &snr);
        s_next = millis() + BA_SETTLE_MS;
        return;
    }

    si_rssi_snr(mode_of(vfos[active_vfo].mod), &rssi, &snr);
    s_rssi = rssi;
    s_snr = snr;

    uint32_t f = s_range.start + (uint32_t)s_chan * s_range.step;

    if (snr >= BA_SNR_THR) {
        if (s_cand >= 0 &&
            (uint16_t)(s_chan - s_cand_last) <= 2u) {
            BandMark *m = &s_marks[s_cand];
            if (snr > m->snr) {
                m->snr = snr;
                m->f10 = f;
            }
        } else {
            if (s_count < BA_MARK_MAX) {
                s_cand = (int16_t)s_count;
            } else {
                s_cand = -1;
            }
            add_mark(f, snr);
        }
        s_cand_last = s_chan;
    } else if (s_cand >= 0 && (uint16_t)(s_chan - s_cand_last) > 1u) {
        s_cand = -1;
    }

    s_done++;
    s_chan++;

    if (s_chan >= s_chans) {
        scan_finish();
        return;
    }

    tune_scan(s_range.start + (uint32_t)s_chan * s_range.step);
    s_next = millis() + BA_SETTLE_MS;
}

void bandapp_update(void)
{
    if (!s_active || !s_scanning) {
        return;
    }
    uint32_t now = millis();
    if ((int32_t)(now - s_next) < 0) {
        return;
    }
    scan_tick();
}

void bandapp_station_step(int dir)
{
    if (!s_active || s_scanning) {
        return;
    }
    if (!s_count) {
        return;
    }
    uint16_t n = s_count;
    s_sel = (uint16_t)((s_sel + n + (dir > 0 ? 1 : n - 1u)) % n);
    tune(s_marks[s_sel].f10);
    s_snr = s_marks[s_sel].snr;
    set_audio(true);
}

void bandapp_freq_step(int dir)
{
    if (!s_active || s_scanning) {
        return;
    }
    uint32_t step = s_range.step;
    uint32_t first = s_range.start;
    uint32_t last = s_range.end > step ? s_range.end - step : s_range.start;
    int32_t f = (int32_t)s_cur + (dir > 0 ? (int32_t)step : -(int32_t)step);

    if (f < (int32_t)first) {
        f = (int32_t)last;
    } else if (f > (int32_t)last) {
        f = (int32_t)first;
    }
    tune((uint32_t)f);
    set_audio(true);
}

void bandapp_band_step(int dir)
{
    if (!s_active) {
        return;
    }
    uint8_t n = bands_count();
    uint8_t idx = s_band;
    for (uint8_t i = 0; i < n; i++) {
        if (dir > 0) {
            idx = (uint8_t)((idx + 1u) % n);
        } else {
            idx = idx ? (uint8_t)(idx - 1u) : (uint8_t)(n - 1u);
        }
        if (band_ok(idx)) {
            break;
        }
    }
    select_band(idx);
    if (!apply_mode()) {
        return;
    }
    tune(s_range.start);
    rescan_from(s_range.start);
}
