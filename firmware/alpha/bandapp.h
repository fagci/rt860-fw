#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t f10;
    uint8_t snr;
} BandMark;

bool bandapp_start(void);
void bandapp_stop(bool keep_freq);
void bandapp_update(void);
bool bandapp_active(void);

void bandapp_rescan(void);
void bandapp_station_step(int dir);
void bandapp_freq_step(int dir);
void bandapp_band_step(int dir);

uint32_t bandapp_freq(void);
const char *bandapp_name(void);
uint32_t bandapp_start_f(void);
uint32_t bandapp_end_f(void);
uint8_t bandapp_rssi(void);
uint8_t bandapp_snr(void);
bool bandapp_scanning(void);
uint16_t bandapp_found(void);
uint16_t bandapp_scan_percent(void);
const BandMark *bandapp_at(uint16_t index);
