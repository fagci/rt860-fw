#include "battery.h"

#include "hal.h"
#include "keys.h"
#include "w25q.h"

#define BATT_ADC_CHANNEL 7u
#define BATT_CAL_OFFSET  0x10u
#define BATT_CAL_SIZE    15u
#define BATT_VALID_MIN   30u
#define BATT_VALID_MAX   100u

static const uint8_t DEFAULT_CAL[BATT_CAL_SIZE] = {
    0x3A, 0x3C, 0x3F, 0x41, 0x44, 0x47, 0x4A, 0x4B,
    0x4C, 0x4D, 0x4E, 0x4F, 0x50, 0x51, 0x52,
};

static uint8_t s_cal[BATT_CAL_SIZE];
static uint8_t s_voltage;
static uint8_t s_level;
static bool s_valid;
static bool s_ready;

static uint8_t level_from_voltage(uint8_t voltage)
{
    uint8_t i;
    for (i = BATT_CAL_SIZE; i > 0u; i--) {
        if (voltage > s_cal[i - 1u]) {
            break;
        }
    }
    return i;
}

static bool calibration_valid(const uint8_t *cal)
{
    for (uint8_t i = 1u; i < BATT_CAL_SIZE; i++) {
        if (cal[i] <= cal[i - 1u]) {
            return false;
        }
    }
    return true;
}

static bool load_calibration(uint32_t addr)
{
    uint8_t raw[0x20];
    w25q_read(addr, raw, sizeof(raw));
    if (raw[0] != 0x9Au || raw[1] != 0x00u) {
        return false;
    }

    const uint8_t *cal = &raw[BATT_CAL_OFFSET];
    if (!calibration_valid(cal)) {
        return false;
    }

    for (uint8_t i = 0u; i < BATT_CAL_SIZE; i++) {
        s_cal[i] = cal[i];
    }
    return true;
}

void battery_init(void)
{
    for (uint8_t i = 0u; i < BATT_CAL_SIZE; i++) {
        s_cal[i] = DEFAULT_CAL[i];
    }

    if (w25q_present()) {
        if (!load_calibration(0x0000u)) {
            (void)load_calibration(0x1000u);
        }
    }

    gpio_mode(GPIOA, BATT_ADC_CHANNEL, PIN_MODE_ANALOG);
    gpio_pull(GPIOA, BATT_ADC_CHANNEL, PIN_PULL_NONE);

    s_ready = true;
    (void)battery_update();
}

bool battery_update(void)
{
    if (!s_ready) {
        return false;
    }

    uint16_t adc = keys_adc_read_avg(BATT_ADC_CHANNEL);
    uint8_t voltage = (uint8_t)((adc * 4u) / 66u);
    bool valid = voltage >= BATT_VALID_MIN && voltage <= BATT_VALID_MAX;
    uint8_t level = valid ? level_from_voltage(voltage) : 0u;

    bool changed = valid != s_valid || voltage != s_voltage ||
                   level != s_level;
    s_voltage = voltage;
    s_level = level;
    s_valid = valid;
    return changed;
}

uint8_t battery_voltage_01v(void)
{
    return s_voltage;
}

uint8_t battery_level(void)
{
    return s_level;
}

uint8_t battery_calibration(uint8_t index)
{
    return index < BATT_CAL_SIZE ? s_cal[index] : 0u;
}

bool battery_valid(void)
{
    return s_valid;
}
