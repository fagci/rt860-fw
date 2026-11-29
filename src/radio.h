#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "bands.h"

typedef enum {
    DEV_SI = 0,
    DEV_BK,
} Device;

typedef struct {
    uint32_t f10;
    uint8_t band;
    uint8_t mod;
    uint32_t step;
    uint8_t radio;  /* фактический приёмник */
    uint8_t manual; /* 1 — выбран вручную, 0 — авто */
} Vfo;

extern Vfo vfos[2];
extern uint8_t active_vfo;

void radio_init(void);
void radio_apply(void);
void radio_retune(void);
void radio_select_vfo(uint8_t index);
void radio_tune(uint32_t f10, bool apply);
void radio_scan_tune(uint32_t f10);
void radio_set_band(int index);
void radio_next_band(int dir);
void radio_cycle_type(int dir);
void radio_step(int dir);
bool radio_entry(uint32_t f10);
void radio_update(void);
uint8_t radio_rssi(void);
uint16_t radio_rssi_raw(void);
uint8_t radio_rssi_percent(void);
int16_t radio_rssi_dbm(void);
bool radio_rssi_valid(void);
void radio_audio(bool on);
void radio_force_audio(bool on);
bool radio_squelch_open(void);
void radio_squelch_toggle(void);
bool radio_squelch_forced(void);
const char *radio_device_name(void);
const char *radio_ant_name(void);
const char *radio_conn_name(void);
void radio_conn_next(void);
void radio_ant_next(void);
void radio_ant_auto(void);
void radio_next_receiver(void);
bool radio_manual_receiver(void);
const Band *radio_band(void);
void radio_set_freq_only(uint32_t f10);
bool radio_tx(bool on);
bool radio_tx_active(void);
bool radio_tx_tot(void);
void radio_tx_power_toggle(void);
bool radio_tx_power_low(void);
