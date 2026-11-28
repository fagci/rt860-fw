#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SI_MODE_FM = 0,
    SI_MODE_AM,
    SI_MODE_LSB,
    SI_MODE_USB,
} SiMode;

void si_init(void);
bool si_present(void);
bool si_acquire(SiMode mode);
void si_tune(uint32_t f10, SiMode mode);
void si_tune_fast(uint32_t f10, SiMode mode);
uint8_t si_rssi(SiMode mode);
void si_rssi_snr(SiMode mode, uint8_t *rssi, uint8_t *snr);
void si_set_volume(uint8_t volume);
void si_set_agc(bool disable, uint8_t index);
bool si_patch_ok(void);
const char *si_patch_name(void);
