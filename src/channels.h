#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Стоковые каналы RT-860 во W25Q32 (см. AGENTS.md).
 *
 * Два банка по 1024 записи 0x30: Area A — 0x004000, Area B — 0x010000.
 * Первая зона (Zone-001) каждой области лежит по 0x01C000 / 0x03C000
 * и содержит u16-идентификаторы каналов с +0x14. Список каналов alpha
 * собирается по этим идентификаторам; если зона пуста, банк сканируется
 * целиком. Запись: +0 4 Б флаги, +4 RX CTC/DCS, +6 u32 RX (10 Гц),
 * +0x0a u32 TX, +0x0e TX CTC/DCS, +0x10 16 Б флаги, +0x20 имя[16]. */

#define CH_NAME_LEN 16

#define CH_AREA_A 0u
#define CH_AREA_B 1u
#define CH_AREA_COUNT 2u

typedef struct {
    uint16_t slot; /* индекс записи в банке, 0..1023 */
    uint32_t f10;  /* частота приёма, 10 Гц */
    uint16_t tone_rx;
    uint16_t tone_tx;
    uint8_t flags; /* байт +0x10 (доступность/модуляция у стока) */
    char name[CH_NAME_LEN + 1u];
} Channel;

void chan_init(void);
uint8_t chan_area(void);
const char *chan_area_name(void);
uint16_t chan_area_set(uint8_t area); /* 0..CH_AREA_COUNT-1 */

uint16_t chan_count(void);
const char *chan_zone_name(void);
bool chan_get(uint16_t index, Channel *out);
bool chan_apply(uint16_t index);
