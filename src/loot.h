#pragma once

#include <stdbool.h>
#include <stdint.h>

#define LOOT_MAX 64

#define LOOT_BLACK 0x01u
#define LOOT_WHITE 0x02u
#define LOOT_OPEN  0x04u /* runtime: сигнал есть сейчас */

typedef enum {
    LOOT_SORT_TIME = 0,
    LOOT_SORT_DUR,
    LOOT_SORT_BL,
    LOOT_SORT_F,
    LOOT_SORT_COUNT
} LootSort;

typedef struct {
    uint32_t f10;
    uint16_t last_s; /* сек (millis()/1000), wrap ~18 ч */
    uint16_t dur_s;  /* сек, накопительно */
    uint8_t mod;
    uint8_t band;
    uint8_t radio; /* фактический приёмник (DEV_SI/DEV_BK) */
    uint8_t peak;  /* пик RSSI: raw >> 1 (дБм = peak - 160) */
    uint8_t flags; /* LOOT_BLACK / LOOT_WHITE / LOOT_OPEN */
    uint8_t hits;  /* сколько раз открывался (0..15) */
} LootEntry;

void loot_clear(void);
uint8_t loot_count(void);
const LootEntry *loot_at(uint8_t index);
uint16_t loot_age_s(uint8_t index);

int loot_add(uint32_t f10, uint8_t mod, uint8_t band, uint8_t radio,
             uint16_t rssi_raw);
LootEntry *loot_hit(uint32_t f10, uint8_t mod, uint8_t band, uint8_t radio,
                    uint16_t rssi_raw);
void loot_standby(void);
void loot_remove(uint8_t index);
bool loot_contains(uint32_t f10);
void loot_manual_add(void);

int loot_mark(uint32_t f10, uint8_t mod, uint8_t band, uint8_t radio,
              uint8_t flags);
void loot_toggle_flag(uint8_t index, uint8_t flag);
bool loot_skip(uint32_t f10, uint32_t tol);
uint8_t loot_flags(uint8_t index);

void loot_sort(uint8_t mode, bool reverse);
