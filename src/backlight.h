#pragma once

#include <stdint.h>

#define BACKLIGHT_LEVELS 10u

void backlight_init(void);
/* 0 — выключена, 9 — максимум. ШИМ ~10 кГц на PA5 через DMA/TIM7. */
void backlight_set_level(uint8_t level);
uint8_t backlight_level(void);
