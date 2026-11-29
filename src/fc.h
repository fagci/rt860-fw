#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FC_OFF = 0,
    FC_SCAN,
    FC_HOLD,
} FcState;

void fc_start(void);
void fc_stop(bool keep_freq);
void fc_update(void);
bool fc_active(void);
FcState fc_state(void);
uint32_t fc_freq(void);
uint8_t fc_rssi(void);
const char *fc_band_name(void);
void fc_next_band(void);
void fc_band_step(int dir);
void fc_time_adjust(int dir);
const char *fc_time_name(void);
