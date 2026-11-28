#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* W25Qxx на SPI1: PB3 SCK, PB4 MISO, PB5 MOSI, PA15 /CS. */
bool w25q_init(void);
bool w25q_present(void);
uint32_t w25q_jedec(void);
uint32_t w25q_size(void);

void w25q_read(uint32_t addr, void *dst, uint32_t len);
bool w25q_write(uint32_t addr, const void *src, uint32_t len);
bool w25q_erase_sector(uint32_t addr);

uint8_t w25q_status(void);
