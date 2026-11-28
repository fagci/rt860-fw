#pragma once

#include <stdint.h>

#define KEY_NONE 0xFFu
#define KEY_PTT  18u

typedef struct {
    uint8_t pressed;
    uint8_t released;
    uint8_t held;
    uint8_t was_long;
    uint8_t repeat;
} KeyEvent;

void keys_init(void);
KeyEvent keys_poll(void);
uint8_t keys_current(void);
uint16_t keys_adc_read_avg(uint8_t channel);
