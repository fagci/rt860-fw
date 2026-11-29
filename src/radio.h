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
    uint8_t bw;     /* индекс полосы BK4819 (0 = 6 кГц, 3 = 10 кГц) */
    uint32_t step;
    uint8_t radio;  /* фактический приёмник */
    uint8_t manual; /* 1 — выбран вручную, 0 — авто */
    uint8_t chan_mode;   /* 1 — канальный режим VFO (MR) */
    uint16_t chan_index; /* индекс канала в текущем списке */
} Vfo;

extern Vfo vfos[2];
extern uint8_t active_vfo;

void radio_init(void);
void radio_apply(void);
void radio_retune(void);
void radio_select_vfo(uint8_t index);
void radio_set_mod(uint8_t mod);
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
void radio_tx_power_adjust(int8_t dir);
bool radio_tx_enabled(void);
void radio_tx_enable_adjust(int8_t dir);
const char *radio_tx_time_name(void);
void radio_tx_time_adjust(int8_t dir);
bool radio_busy_tx(void);
void radio_busy_tx_adjust(int8_t dir);

/* Параметры общего меню (по образцу radio_menu в rt880-fw). */
const char *radio_step_name(void);
void radio_step_adjust(int8_t dir);
const char *radio_filter_name(void);
void radio_filter_adjust(int8_t dir);
const char *radio_receiver_name(void);
void radio_receiver_adjust(int8_t dir);
void radio_mod_adjust(int8_t dir);
const char *radio_bw_name(void);
void radio_bw_adjust(int8_t dir);
uint8_t radio_sql_level(void);
void radio_sql_adjust(int8_t dir);
const char *radio_gain_name(void);
void radio_gain_adjust(int8_t dir);
const char *radio_afc_name(void);
void radio_afc_adjust(int8_t dir);
uint8_t radio_sql_open_level(void);
void radio_sql_open_adjust(int8_t dir);
uint8_t radio_sql_close_level(void);
void radio_sql_close_adjust(int8_t dir);
const char *radio_bound_name(void);
void radio_bound_adjust(int8_t dir);
uint8_t radio_deviation(void);
void radio_deviation_adjust(int8_t dir);
uint8_t radio_mic(void);
void radio_mic_adjust(int8_t dir);
void radio_apply_af_eq(void);
