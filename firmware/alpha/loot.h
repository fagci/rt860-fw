#pragma once

#include <stdbool.h>
#include <stdint.h>

#define LOOT_MAX 32

#define LOOT_BLACK 0x01u
#define LOOT_WHITE 0x02u

typedef struct {
    uint32_t f10;
    uint8_t mod;
    uint8_t band;
    uint8_t rssi;
    uint8_t flags; /* LOOT_BLACK / LOOT_WHITE */
} LootEntry;

void loot_clear(void);
uint8_t loot_count(void);
const LootEntry *loot_at(uint8_t index);
int loot_add(uint32_t f10, uint8_t mod, uint8_t band, uint8_t rssi);
void loot_remove(uint8_t index);
bool loot_contains(uint32_t f10);
void loot_manual_add(void);
int loot_mark(uint32_t f10, uint8_t mod, uint8_t band, uint8_t flags);
void loot_toggle_flag(uint8_t index, uint8_t flag);
bool loot_skip(uint32_t f10, uint32_t tol);
uint8_t loot_flags(uint8_t index);
