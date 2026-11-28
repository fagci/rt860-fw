#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SCAN_OFF = 0,
    SCAN_RUN,
    SCAN_HOLD,
} ScanState;

void scan_start(void);
void scan_stop(void);
void scan_update(void);
bool scan_active(void);
ScanState scan_state(void);
uint32_t scan_freq(void);
void scan_capture(void);
