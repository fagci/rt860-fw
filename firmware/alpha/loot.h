#pragma once

#include <stdbool.h>
#include <stdint.h>

#define LOOT_MAX 32

typedef struct {
    uint32_t f10;
    uint8_t mod;
    uint8_t band;
    uint8_t rssi;
} LootEntry;

void loot_clear(void);
uint8_t loot_count(void);
const LootEntry *loot_at(uint8_t index);
int loot_add(uint32_t f10, uint8_t mod, uint8_t band, uint8_t rssi);
void loot_remove(uint8_t index);
bool loot_contains(uint32_t f10);
void loot_manual_add(void);
