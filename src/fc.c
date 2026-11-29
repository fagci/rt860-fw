#include "bands.h"
#include "bk4819.h"
#include "fc.h"
#include "hal.h"
#include "loot.h"
#include "radio.h"

#define FC_HITS 2u
#define FC_HIT_TOL 300u
#define FC_RESUME_MS 600u
#define FC_SWITCH_SCANS 2u
#define FC_THRESHOLD 0x0244u

typedef struct {
    const char *name;
    uint32_t rep;
    uint32_t lo;
    uint32_t hi;
    uint16_t filter;
} FcBand;

static const FcBand FC_BANDS[] = {
    { "VHF", 14500000u, 3000000u, 28000000u, BK_FILTER_VHF },
    { "UHF", 43300000u, 28000000u, 80000000u, BK_FILTER_UHF },
    { "800", 90000000u, 80000000u, 130000000u, BK_FILTER_800 },
};
#define FC_BAND_COUNT ((uint8_t)(sizeof(FC_BANDS) / sizeof(FC_BANDS[0])))

static FcState s_state;
static uint8_t s_band;
static uint8_t s_switch_count;
static uint8_t s_hits;
static uint32_t s_last_hit;
static uint32_t s_current;
static uint32_t s_stopped;
static uint32_t s_drop_since;
static uint32_t s_next_poll;
static uint8_t s_rssi;
static uint8_t s_time_code = 1u; /* 0.4 s, как прежний FC_TIME_CODE */
static Vfo s_saved;

static bool accepted(uint32_t f)
{
    const FcBand *b = &FC_BANDS[s_band];
    if (f < b->lo || f >= b->hi) {
        return false;
    }
    if (f >= 8800000u && f <= 10800000u) {
        return false;
    }
    return true;
}

static uint32_t round_to_step(uint32_t f)
{
    uint32_t step = vfos[active_vfo].step;
    if (!step) {
        return f;
    }
    return ((f + step / 2u) / step) * step;
}

static uint32_t near(uint32_t a, uint32_t b)
{
    return a > b ? a - b : b - a;
}

static void select_band_filter(void)
{
    bk_select_filter(FC_BANDS[s_band].filter);
}

static void enable_scan(void)
{
    bk_rx_on();
    bk_fc_start(s_time_code, FC_THRESHOLD);
    s_state = FC_SCAN;
    s_hits = 0u;
    s_last_hit = 0u;
    s_next_poll = millis() + 200u;
}

static bool carrier_present(uint32_t f)
{
    uint32_t off = f + 200000u; /* +200 kHz */
    if (off > 130000000u) {
        off = f - 200000u;
    }
    bk_tune(f);
    delay_cycles(100000u);
    uint16_t on = bk_rssi();
    bk_tune(off);
    delay_cycles(100000u);
    uint16_t noise = bk_rssi();
    return on > noise + 12u;
}

static void stop_on_hit(uint32_t f)
{
    bk_fc_stop();
    bk_rx_on();
    bk_set_fm();
    bk_tune(f);
    s_state = FC_HOLD;
    s_stopped = f;
    s_drop_since = 0u;
    s_hits = 0u;
    uint16_t raw = bk_rssi();
    s_rssi = (uint8_t)(raw > 255u ? 255u : raw);
    radio_force_audio(true);
    (void)loot_hit(f, MOD_FM, vfos[active_vfo].band, DEV_BK, raw);
}

static void resume_scan(void)
{
    loot_standby();
    radio_force_audio(false);
    select_band_filter();
    enable_scan();
}

static void switch_band(void)
{
    s_band = (uint8_t)((s_band + 1u) % FC_BAND_COUNT);
    s_switch_count = 0u;
    select_band_filter();
}

void fc_start(void)
{
    s_saved = vfos[active_vfo];
    s_state = FC_SCAN;
    s_band = 0u;
    s_switch_count = 0u;
    s_hits = 0u;
    s_last_hit = 0u;
    s_current = 0u;
    s_stopped = 0u;
    s_drop_since = 0u;
    s_rssi = 0u;

    vfos[active_vfo].radio = DEV_BK;
    vfos[active_vfo].manual = 1u;
    radio_set_mod(MOD_FM);
    vfos[active_vfo].step = 625u; /* округление FC — 6.25 кГц */
    vfos[active_vfo].band = (uint8_t)band_first_of_type(BTYPE_FM) + 1u;
    vfos[active_vfo].f10 = FC_BANDS[0].rep;
    radio_force_audio(false);
    bk_rx_on();
    bk_set_fm();
    select_band_filter();
    enable_scan();
}

void fc_stop(bool keep_freq)
{
    if (s_state == FC_OFF) {
        return;
    }
    bk_fc_stop();
    s_state = FC_OFF;
    loot_standby();

    if (keep_freq && s_stopped != 0u) {
        uint32_t f = round_to_step(s_stopped);
        int idx = band_find(f);
        if (idx >= 0) {
            vfos[active_vfo].f10 = f;
            vfos[active_vfo].band = (uint8_t)idx;
            radio_set_mod(band_at((uint8_t)idx)->mod);
            vfos[active_vfo].step = band_at((uint8_t)idx)->step;
        } else {
            vfos[active_vfo] = s_saved;
        }
    } else {
        vfos[active_vfo] = s_saved;
    }

    radio_force_audio(false);
    radio_audio(true);
    radio_apply();
}

bool fc_active(void)
{
    return s_state != FC_OFF;
}

FcState fc_state(void)
{
    return s_state;
}

uint32_t fc_freq(void)
{
    return round_to_step(s_state == FC_HOLD ? s_stopped : s_current);
}

uint8_t fc_rssi(void)
{
    return s_rssi;
}

const char *fc_band_name(void)
{
    return FC_BANDS[s_band].name;
}

void fc_next_band(void)
{
    if (s_state == FC_OFF) {
        return;
    }
    if (s_state == FC_HOLD) {
        s_state = FC_SCAN;
    }
    switch_band();
    resume_scan();
}

void fc_band_step(int dir)
{
    if (s_state == FC_OFF) {
        return;
    }
    if (s_state == FC_HOLD) {
        s_state = FC_SCAN;
    }
    int idx = (int)s_band + (dir >= 0 ? 1 : -1);
    idx = (idx + (int)FC_BAND_COUNT) % (int)FC_BAND_COUNT;
    s_band = (uint8_t)idx;
    s_switch_count = 0u;
    select_band_filter();
    resume_scan();
}

void fc_update(void)
{
    if (s_state == FC_OFF) {
        return;
    }

    uint32_t now = millis();

    if (s_state == FC_HOLD) {
        if ((int32_t)(now - s_next_poll) < 0) {
            return;
        }
        s_next_poll = now + 100u;
        uint16_t raw = bk_rssi();
        s_rssi = (uint8_t)(raw > 255u ? 255u : raw);
        (void)loot_hit(s_stopped, MOD_FM, vfos[active_vfo].band, DEV_BK, raw);
        if (raw < 60u) {
            if (s_drop_since == 0u) {
                s_drop_since = now;
            } else if ((uint32_t)(now - s_drop_since) >= FC_RESUME_MS) {
                s_stopped = 0u;
                resume_scan();
            }
        } else {
            s_drop_since = 0u;
        }
        return;
    }

    if ((int32_t)(now - s_next_poll) < 0) {
        return;
    }
    s_next_poll = now + 200u;

    uint32_t f = 0u;
    if (!bk_fc_result(&f)) {
        return;
    }
    s_current = f;

    if (!accepted(f)) {
        s_hits = 0u;
        s_switch_count++;
        if (s_switch_count >= FC_SWITCH_SCANS) {
            switch_band();
        }
        return;
    }

    if (s_last_hit && near(f, s_last_hit) < FC_HIT_TOL) {
        s_hits++;
    } else {
        s_hits = 1u;
    }
    s_last_hit = f;

    if (s_hits >= FC_HITS) {
        bk_fc_stop();
        if (carrier_present(f)) {
            stop_on_hit(f);
        } else {
            select_band_filter();
            enable_scan();
        }
    }
}

void fc_time_adjust(int dir)
{
    s_time_code = (uint8_t)((s_time_code + 4u + (dir > 0 ? 1u : 3u)) % 4u);
    if (s_state == FC_SCAN) {
        bk_fc_start(s_time_code, FC_THRESHOLD);
    }
}

const char *fc_time_name(void)
{
    static const char *const names[4] = { "0.2s", "0.4s", "0.8s", "1.6s" };
    return names[s_time_code];
}
