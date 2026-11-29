#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SCAN_OFF = 0,
    SCAN_RUN,
    SCAN_CONFIRM,
    SCAN_HOLD,
} ScanState;

bool scan_start(void);
void scan_stop(void);
void scan_capture(void);
void scan_update(void);
bool scan_active(void);
ScanState scan_state(void);
uint32_t scan_freq(void);

void scan_begin_edit(void);
void scan_edit_set_start(uint32_t f10);
void scan_edit_set_end(uint32_t f10);
void scan_edit_cancel(void);

void scan_step_adjust(int dir);
void scan_delay_adjust(int dir);
void scan_skip_current(uint8_t flags);

uint32_t scan_range_start(void);
uint32_t scan_range_end(void);
uint32_t scan_step(void);
const char *scan_step_name(void);
uint16_t scan_delay_us(void);
uint32_t scan_stay_ms(void);
const char *scan_stay_name(void);
void scan_stay_adjust(int dir);
uint32_t scan_listen_ms(void);
const char *scan_listen_name(void);
void scan_listen_adjust(int dir);
uint8_t scan_mode(void);
const char *scan_mode_name(void);
void scan_mode_adjust(int dir);
uint8_t scan_auto_blacklist(void);
void scan_auto_blacklist_adjust(int dir);
bool scan_use_lists(void);
void scan_use_lists_adjust(int dir);
bool scan_skip_garbage(void);
void scan_skip_garbage_adjust(int dir);
uint16_t scan_cps(void);
int16_t scan_floor_dbm(void);
int16_t scan_thr_dbm(void);
int16_t scan_peak_dbm(void);
