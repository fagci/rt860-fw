#include "bands.h"

#define KHZ 100u
#define MHZ 100000u

/* План диапазонов 1:1 как в rt880-fw (src/bands.cpp): вещательные КВ-полосы,
 * любительские SSB-участки и службы. Частоты внутри — 10 Гц. */
static const Band BANDS[] = {
    { "LW",   153u * KHZ,     279u * KHZ,     9u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "MW",   520u * KHZ,     1710u * KHZ,    9u * KHZ,    MOD_AM,  BTYPE_AM,  true },

    { "120M", 2300u * KHZ,    2495u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "90M",  3200u * KHZ,    3400u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "75M",  3900u * KHZ,    4000u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "60M",  4750u * KHZ,    5060u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "49M",  5900u * KHZ,    6200u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "41M",  7200u * KHZ,    7450u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "31M",  9400u * KHZ,    9900u * KHZ,    5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "25M",  11600u * KHZ,   12100u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "22M",  13570u * KHZ,   13870u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "19M",  15100u * KHZ,   15800u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "16M",  17480u * KHZ,   17900u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "15M",  18900u * KHZ,   19020u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "13M",  21450u * KHZ,   21850u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },
    { "11M",  25670u * KHZ,   26100u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  true },

    { "CB",   26965u * KHZ,   27405u * KHZ,   10u * KHZ,   MOD_AM,  BTYPE_AM,  true },
    { "AIR",  118000u * KHZ,  136000u * KHZ,  25u * KHZ,   MOD_AM,  BTYPE_AM,  true },

    { "160M", 1800u * KHZ,    2000u * KHZ,    1u * KHZ,    MOD_LSB, BTYPE_SSB, true },
    { "80M",  3500u * KHZ,    3800u * KHZ,    1u * KHZ,    MOD_LSB, BTYPE_SSB, true },
    { "60M",  5300u * KHZ,    5410u * KHZ,    1u * KHZ,    MOD_USB, BTYPE_SSB, true },
    { "40M",  7000u * KHZ,    7200u * KHZ,    1u * KHZ,    MOD_LSB, BTYPE_SSB, true },
    { "30M",  10100u * KHZ,   10150u * KHZ,   1u * KHZ,    MOD_USB, BTYPE_SSB, true },
    { "20M",  14000u * KHZ,   14350u * KHZ,   1u * KHZ,    MOD_USB, BTYPE_SSB, true },
    { "17M",  18068u * KHZ,   18168u * KHZ,   1u * KHZ,    MOD_USB, BTYPE_SSB, true },
    { "15M",  21000u * KHZ,   21450u * KHZ,   1u * KHZ,    MOD_USB, BTYPE_SSB, true },
    { "12M",  24890u * KHZ,   24990u * KHZ,   1u * KHZ,    MOD_USB, BTYPE_SSB, true },
    { "10M",  28000u * KHZ,   29700u * KHZ,   1u * KHZ,    MOD_USB, BTYPE_SSB, true },

    { "FMBC", 64000u * KHZ,   108000u * KHZ,  100u * KHZ,  MOD_WFM, BTYPE_FM,  true },
    { "2M",   144000u * KHZ,  146000u * KHZ,  25u * KHZ,   MOD_FM,  BTYPE_FM,  true },
    { "MAR",  156000u * KHZ,  163000u * KHZ,  25u * KHZ,   MOD_FM,  BTYPE_FM,  true },
    { "70CM", 430000u * KHZ,  440000u * KHZ,  25u * KHZ,   MOD_FM,  BTYPE_FM,  true },
    { "PMR",  446000u * KHZ,  446200u * KHZ,  25u * KHZ,   MOD_FM,  BTYPE_FM,  true },

    /* Общие диапазоны: вне списка переключения, только подхват частоты. */
    { "HF",   100u * KHZ,     30000u * KHZ,   5u * KHZ,    MOD_AM,  BTYPE_AM,  false },
    { "V/UHF", 30000u * KHZ,  1340000u * KHZ, 25u * KHZ,   MOD_FM,  BTYPE_FM,  false },
};

#define BAND_COUNT ((uint8_t)(sizeof(BANDS) / sizeof(BANDS[0])))

uint8_t bands_count(void)
{
    return BAND_COUNT;
}

const Band *band_at(uint8_t index)
{
    if (index >= BAND_COUNT) {
        return &BANDS[0];
    }
    return &BANDS[index];
}

int band_find(uint32_t f10)
{
    for (uint8_t i = 0; i < BAND_COUNT; i++) {
        if (f10 >= BANDS[i].start && f10 <= BANDS[i].end) {
            return (int)i;
        }
    }
    return -1;
}

int band_first_of_type(uint8_t type)
{
    for (uint8_t i = 0; i < BAND_COUNT; i++) {
        if (BANDS[i].selectable && BANDS[i].type == type) {
            return (int)i;
        }
    }
    return 0;
}

int band_next_of_type(int index, int dir)
{
    if (index < 0 || index >= (int)BAND_COUNT || !BANDS[index].selectable) {
        return band_first_of_type(BTYPE_AM);
    }
    uint8_t type = BANDS[index].type;
    int i = index;
    for (uint8_t n = 0; n < BAND_COUNT; n++) {
        i += dir;
        if (i < 0) {
            i = (int)BAND_COUNT - 1;
        } else if (i >= (int)BAND_COUNT) {
            i = 0;
        }
        if (BANDS[i].selectable && BANDS[i].type == type) {
            return i;
        }
    }
    return index;
}


uint8_t band_type_of(int index)
{
    if (index < 0 || index >= (int)BAND_COUNT) {
        return BTYPE_AM;
    }
    return BANDS[index].type;
}

const char *band_type_name(uint8_t type)
{
    switch (type) {
    case BTYPE_AM: return "AM";
    case BTYPE_SSB: return "SSB";
    case BTYPE_FM: return "FM";
    default: return "?";
    }
}

const char *mod_name(uint8_t mod)
{
    switch (mod) {
    case MOD_AM: return "AM";
    case MOD_LSB: return "LSB";
    case MOD_USB: return "USB";
    case MOD_FM: return "FM";
    case MOD_WFM: return "WFM";
    default: return "?";
    }
}
