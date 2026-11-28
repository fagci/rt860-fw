#include "bands.h"
#include "hal.h"
#include "loot.h"
#include "radio.h"
#include "scan.h"

#define SCAN_STEP_MS 70u
#define SCAN_MON_MS 100u
#define SCAN_HOLD_DROP_MS 450u
#define SCAN_THRESHOLD 28u
#define SCAN_HYST 6u

static ScanState s_state;
static uint32_t s_next_step;
static uint32_t s_hold_since;
static uint32_t s_drop_since;
static uint8_t s_prev_pct;

void scan_start(void)
{
    radio_audio(false);
    s_state = SCAN_RUN;
    s_next_step = millis();
    s_prev_pct = 0u;
}

void scan_stop(void)
{
    s_state = SCAN_OFF;
    radio_audio(true);
    radio_apply();
}

void scan_capture(void)
{
    s_state = SCAN_OFF;
    radio_audio(true);
    radio_apply();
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
    return vfos[active_vfo].f10;
}

void scan_update(void)
{
    if (s_state == SCAN_OFF) {
        return;
    }

    Vfo *v = &vfos[active_vfo];
    const Band *b = band_at(v->band);
    uint32_t now = millis();

    if (s_state == SCAN_RUN) {
        if ((int32_t)(now - s_next_step) < 0) {
            return;
        }
        s_next_step = now + SCAN_STEP_MS;

        uint32_t f = v->f10 + v->step;
        if (f > b->end) {
            f = b->start;
        }
        radio_tune(f, true);
        (void)radio_rssi();
        uint8_t pct = radio_rssi_percent();
        s_prev_pct = pct;

        if (pct >= SCAN_THRESHOLD) {
            s_state = SCAN_HOLD;
            s_hold_since = now;
            s_drop_since = 0u;
            radio_audio(true);
            loot_add(v->f10, v->mod, v->band, pct);
        } else {
            radio_audio(false);
        }
        return;
    }

    if (s_state == SCAN_HOLD) {
        if ((int32_t)(now - s_hold_since) < (int32_t)SCAN_MON_MS) {
            return;
        }
        s_hold_since = now;

        (void)radio_rssi();
        uint8_t pct = radio_rssi_percent();
        if (pct + SCAN_HYST < s_prev_pct) {
            s_prev_pct = pct;
        } else if (pct > s_prev_pct) {
            s_prev_pct = pct;
        }

        if (pct < SCAN_THRESHOLD - SCAN_HYST) {
            if (s_drop_since == 0u) {
                s_drop_since = now;
            } else if ((uint32_t)(now - s_drop_since) >= SCAN_HOLD_DROP_MS) {
                s_state = SCAN_RUN;
                s_drop_since = 0u;
                radio_audio(false);
                s_next_step = now + SCAN_STEP_MS;
            }
        } else {
            s_drop_since = 0u;
        }
        return;
    }
}
