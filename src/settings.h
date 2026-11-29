#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Отображаемые настройки alpha (пока без сохранения во W25Q). */

bool settings_smeter(void);
void settings_smeter_adjust(int8_t dir);
bool settings_show_level(void);
void settings_show_level_adjust(int8_t dir);

/* Индикатор батареи в статусной строке: 0 — вольты, 1 — проценты. */
uint8_t settings_bat_style(void);
void settings_bat_style_adjust(int8_t dir);
const char *settings_bat_style_name(void);

/* Эквалайзер AF (BK4819): 0..8 = -4..+4 дБ, 4 — 0 дБ. */
uint8_t settings_eq(uint8_t index);
void settings_eq_adjust(uint8_t index, int8_t dir);

bool settings_ptt_lock(void);
void settings_ptt_lock_adjust(int8_t dir);
