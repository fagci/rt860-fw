#pragma once

#include <stdbool.h>

#include "keys.h"

/* Полноэкранное меню по образцу SETTINGS из rt880-fw: Scan, Radio, Display,
 * Battery, Receiver и активный VFO. Открывается долгим MENU с любого экрана. */
void menu_open(void);
void menu_close(void);
bool menu_is_open(void);
void menu_draw(void);
bool menu_key(const KeyEvent *ev);
