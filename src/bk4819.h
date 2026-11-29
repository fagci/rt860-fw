#pragma once

#include <stdbool.h>
#include <stdint.h>

/* REG_33 (GPIO out): в стоке RT-860 биты независимы. 0x08/0x10/0x02 —
 * фильтры (HF/VHF/800), 0x20/0x04 — переключатель антенного разъёма. */
typedef enum {
    BK_FILTER_HF = 0x0008u,             /* КВ, средний разъём */
    BK_FILTER_VHF = 0x0010u | 0x0002u,  /* 30..280 МГц */
    BK_FILTER_UHF = 0x0010u,            /* выше 280 МГц */
    BK_FILTER_800 = 0x0002u,
    BK_CONN_A = 0x0020u,                /* на 172 МГц не влияет */
    BK_CONN_B = 0x0004u,                /* средний/КВ разъём */
    BK_RX_ENABLE = 0x0100u,
} BkFilter;

void bk_init(void);
uint16_t bk_id(void);
uint16_t bk_rev(void);
void bk_idle(void);
void bk_rx_on(void);
bool bk_tune(uint32_t f10);
bool bk_tune_fast(uint32_t f10);
void bk_set_fm(void);
void bk_set_am(void);
uint16_t bk_rssi(void);
uint8_t bk_noise(void);
uint8_t bk_snr(void);
void bk_select_filter(uint16_t bits);
void bk_select_conn(uint16_t bits);
uint16_t bk_filter(void);

void bk_tx_on(uint16_t conn, uint8_t power, uint16_t dev);
void bk_tx_off(void);

void bk_fc_start(uint8_t time_code, uint16_t threshold);
void bk_fc_stop(void);
bool bk_fc_result(uint32_t *f10);
