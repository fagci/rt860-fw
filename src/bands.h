#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MOD_AM = 0,
    MOD_LSB,
    MOD_USB,
    MOD_FM,
    MOD_WFM,
} Mod;

typedef enum {
    BTYPE_AM = 0,
    BTYPE_SSB,
    BTYPE_FM,
    BTYPE_COUNT,
} BandType;

typedef struct {
    const char *name;
    uint32_t start; /* 10 Hz units */
    uint32_t end;   /* inclusive, 10 Hz units */
    uint32_t step;  /* 10 Hz units */
    uint8_t mod;
    uint8_t type;
    bool selectable;
} Band;

uint8_t bands_count(void);
const Band *band_at(uint8_t index);
int band_find(uint32_t f10);
int band_first_of_type(uint8_t type);
int band_next_of_type(int index, int dir);
uint8_t band_type_of(int index);
const char *band_type_name(uint8_t type);
const char *mod_name(uint8_t mod);
