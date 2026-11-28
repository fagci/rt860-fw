#pragma once

#include <stdbool.h>
#include <stdint.h>

void battery_init(void);
bool battery_update(void);
uint8_t battery_voltage_01v(void);
uint8_t battery_level(void);
uint8_t battery_calibration(uint8_t index);
bool battery_valid(void);
