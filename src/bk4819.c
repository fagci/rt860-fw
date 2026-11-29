#include "hal.h"
#include "bk4819.h"

#define BK_MIN 1800000u
#define BK_MAX 134000000u

#define REG_0D 0x0Du
#define REG_0E 0x0Eu
#define REG_30 0x30u
#define REG_32 0x32u
#define REG_33 0x33u
#define REG_38 0x38u
#define REG_39 0x39u
#define REG_43 0x43u
#define REG_47 0x47u
#define REG_48 0x48u
#define REG_65 0x65u
#define REG_67 0x67u
#define REG_73 0x73u
#define REG_7E 0x7Eu

#define REG30_RX 0xBFF1u
#define REG30_CAL 0x0200u /* полный сброс тракта для калибровки (RX выключен) */
#define REG30_VCO_CAL 0x8000u /* импульс только этого бита не гасит RX */

#define AF_FM 1u
#define AF_AM 7u

static uint16_t s_filter = BK_RX_ENABLE;
static uint16_t s_conn;
static uint16_t s_rf_written = 0xFFFFu;
static uint16_t s_reg30 = REG30_RX;
static uint8_t s_gain_index;      /* 0 = AUTO, как AUTO_GAIN_INDEX в rt880-fw */
static int8_t s_afc_user = -1;    /* -1: уровень по модуляции (FM 8, AM 0) */

/* Таблица фиксированного усиления BK4819 — 1:1 из rt880-fw (GAIN_TABLE). */
static const uint16_t GAIN_REGS[BK_GAIN_COUNT] = {
    0x3FFu, 0x3FFu, 0x3F7u, 0x3EFu, 0x3E7u, 0x3E6u, 0x3E5u, 0x3E4u,
    0x3D3u, 0x3B3u, 0x3C3u, 0x3B2u, 0x3C2u, 0x3B1u, 0x3F0u, 0x3E8u,
    0x390u, 0x3A0u, 0x368u, 0x360u, 0x348u, 0x2A0u, 0x301u, 0x20Au,
    0x248u, 0x10Au, 0x201u, 0x109u, 0x200u, 0x001u, 0x100u, 0x000u,
};

static const uint8_t GAIN_DB[BK_GAIN_COUNT] = {
    0u,  0u,  3u,  6u,  8u,  11u, 14u, 17u, 20u, 22u, 25u,
    28u, 31u, 34u, 36u, 39u, 42u, 45u, 48u, 50u, 53u, 56u,
    59u, 62u, 64u, 67u, 70u, 73u, 76u, 78u, 81u, 84u,
};

/* Write-through кэш для регистров, которые читаются перед изменением
 * (RMW): экономит медленное бит-банг чтение. */
static uint16_t s_cache_48 = 0xFFFFu;
static uint16_t s_cache_73 = 0xFFFFu;
static uint16_t s_cache_7e = 0xFFFFu;

static uint16_t *bk_cache_slot(uint8_t reg)
{
    switch (reg) {
    case REG_48: return &s_cache_48;
    case REG_73: return &s_cache_73;
    case REG_7E: return &s_cache_7e;
    default: return 0;
    }
}

static void bk_delay_write(void)
{
    delay_cycles(4u); /* ~0.8 мкс: SCK до 8 МГц по даташиту */
}

static void bk_delay_read(void)
{
    delay_cycles(20u); /* SDA на этой плате поднимается медленно */
}

static void bk_write_byte(uint8_t value)
{
    for (uint8_t bit = 0; bit < 8; bit++) {
        if (value & 0x80u) {
            gpio_set(GPIOC, 15);
        } else {
            gpio_clr(GPIOC, 15);
        }
        bk_delay_write();
        gpio_clr(GPIOC, 13);
        bk_delay_write();
        gpio_set(GPIOC, 13);
        bk_delay_write();
        value <<= 1;
    }
}

static void bk_write_reg(uint8_t reg, uint16_t value)
{
    gpio_clr(GPIOC, 14);
    gpio_clr(GPIOC, 13);
    bk_write_byte(reg);
    bk_write_byte((uint8_t)(value >> 8));
    bk_write_byte((uint8_t)value);
    gpio_set(GPIOC, 14);
    gpio_set(GPIOC, 13);
    gpio_set(GPIOC, 15);
    if (reg == REG_30) {
        s_reg30 = value;
    }
    uint16_t *slot = bk_cache_slot(reg);
    if (slot) {
        *slot = value;
    }
}

static uint16_t bk_read_reg(uint8_t reg)
{
    uint16_t value = 0u;

    gpio_clr(GPIOC, 14);
    gpio_clr(GPIOC, 13);
    bk_write_byte((uint8_t)(0x80u | reg));
    bk_delay_read();

    gpio_mode(GPIOC, 15, PIN_MODE_INPUT);
    gpio_pull(GPIOC, 15, PIN_PULL_UP);

    for (uint8_t bit = 0; bit < 16; bit++) {
        gpio_clr(GPIOC, 13);
        bk_delay_read();
        value <<= 1;
        if (gpio_get(GPIOC, 15)) {
            value |= 1u;
        }
        bk_delay_read();
        gpio_set(GPIOC, 13);
        bk_delay_read();
    }

    gpio_mode(GPIOC, 15, PIN_MODE_OUTPUT);
    gpio_pull(GPIOC, 15, PIN_PULL_NONE);
    gpio_set(GPIOC, 14);
    gpio_set(GPIOC, 15);
    gpio_set(GPIOC, 13);
    return value;
}

static uint16_t bk_read_reg_cfg(uint8_t reg)
{
    uint16_t *slot = bk_cache_slot(reg);
    if (slot && *slot != 0xFFFFu) {
        return *slot;
    }
    uint16_t value = bk_read_reg(reg);
    if (slot) {
        *slot = value;
    }
    return value;
}

static void bk_set_reg_bits(uint8_t reg, uint16_t mask, uint16_t value)
{
    uint16_t r = bk_read_reg_cfg(reg);
    r &= (uint16_t)~mask;
    r |= (uint16_t)(value & mask);
    bk_write_reg(reg, r);
}

static void bk_set_freq(uint32_t f10)
{
    bk_write_reg(REG_38, (uint16_t)(f10 & 0xFFFFu));
    bk_write_reg(REG_39, (uint16_t)(f10 >> 16));
}

/* AGC/тракт из s0v4 (BK4819_Init + SetAGC). */
/* AGC как в k1-fw/rt880: REG_7E только режим+индекс, без DC-битов.
 * gainIndex 0 — AUTO (REG13 = 0x03DF), иначе — фиксированный из таблицы. */
static void bk_agc(bool fm)
{
    bool auto_gain = s_gain_index == 0u;
    uint16_t reg13 = auto_gain ? 0x03DFu : GAIN_REGS[s_gain_index];
    uint16_t r = bk_read_reg_cfg(REG_7E);
    r &= (uint16_t)~((1u << 15) | (7u << 12));
    r |= (uint16_t)(auto_gain ? 0u : (1u << 15));
    r |= (uint16_t)(3u << 12); /* фиксированный индекс 3 */
    bk_write_reg(REG_7E, r);

    bk_write_reg(0x13, reg13);
    bk_write_reg(0x14, fm ? 0x0210u : 0x0000u);
    bk_write_reg(0x49, fm ? 0x2AB2u : 0x1032u);
}

void bk_init(void)
{
    gpio_mode(GPIOC, 13, PIN_MODE_OUTPUT);
    gpio_mode(GPIOC, 14, PIN_MODE_OUTPUT);
    gpio_mode(GPIOC, 15, PIN_MODE_OUTPUT);
    gpio_set(GPIOC, 13);
    gpio_set(GPIOC, 14);
    gpio_set(GPIOC, 15);

    bk_write_reg(0x00, 0x8000u);
    delay_ms(10);
    bk_write_reg(0x00, 0x0000u);

    bk_write_reg(0x37, 0x1D0Fu);
    bk_agc(true);
    bk_write_reg(0x12, 0x037Bu);
    bk_write_reg(0x11, 0x027Bu);
    bk_write_reg(0x10, 0x007Au);
    bk_write_reg(0x7B, 0x8420u);
    bk_write_reg(0x19, 0x1041u);

    /* Последовательность RT-860 из стока (0x08003518): без 0x1E/0x1F/0x26
     * чувствительность и RSSI остаются на уровне шума. */
    s_filter = BK_RX_ENABLE;
    bk_write_reg(REG_33, s_filter);
    bk_write_reg(0x34, 0x0000u);
    bk_write_reg(0x35, 0x0000u);
    bk_write_reg(0x1E, 0x4C58u);
    bk_write_reg(0x1F, 0xA656u);
    bk_write_reg(0x3E, 0xA037u);
    bk_write_reg(0x7D, 0xE940u);
    bk_write_reg(0x26, 0x13A0u);

    bk_write_reg(0x36, 0x0022u);
    bk_write_reg(0x3F, 0x0000u);

    bk_write_reg(0x7D, 0xE940u | 10u);
    bk_write_reg(0x74, 0xAF1Fu);
    bk_write_reg(0x48, 0xB3A8u);
    bk_write_reg(0x24, 0x0000u);
}

uint16_t bk_id(void)
{
    return bk_read_reg(0x00);
}

uint16_t bk_rev(void)
{
    return bk_read_reg(0x01);
}

void bk_idle(void)
{
    bk_write_reg(REG_30, 0x0000u);
}

void bk_rx_on(void)
{
    bk_write_reg(0x36, 0x0000u);
    bk_write_reg(0x37, 0x1F0Fu);
    bk_write_reg(REG_30, REG30_CAL);
    delay_us(1500);
    bk_write_reg(REG_30, REG30_RX);
    delay_us(1500);
}

bool bk_tune(uint32_t f10)
{
    if (f10 < BK_MIN || f10 > BK_MAX) {
        return false;
    }
    /* Сначала валидная частота, затем VCO-калибровка: калибровка на нуле
     * залипает в REG30 и глушит тракт до снятия питания. */
    bk_set_freq(f10);
    bk_write_reg(0x36, 0x0000u);
    bk_write_reg(0x37, 0x1F0Fu);
    bk_write_reg(REG_30, REG30_CAL);
    delay_us(1500);
    bk_write_reg(REG_30, REG30_RX);
    delay_us(1500);
    return true;
}

/* Импульсная перестройка для сканера: PLL перестраивается без выключения
 * приёма (как BK4819_TuneTo(f,false) в rt880-fw). */
bool bk_tune_fast(uint32_t f10)
{
    if (f10 < BK_MIN || f10 > BK_MAX) {
        return false;
    }
    bk_set_freq(f10);
    /* Импульс только VCO_CALIB, как BK4819_TuneTo(f, false) в rt880-fw:
     * RX-link/DSP не выключаются, поэтому RSSI валиден уже на короткой
     * выдержке. ВАЖНО: восстановить именно прежнее значение —
     * bk_write_reg обновляет кэш, и повторная запись s_reg30 после импульса
     * оставляла бы тракт в промежуточном состоянии. */
    uint16_t restore = s_reg30;
    bk_write_reg(REG_30, (uint16_t)(restore & ~REG30_VCO_CAL));
    bk_write_reg(REG_30, restore);
    return true;
}

static void bk_set_af(uint8_t af)
{
    bk_write_reg(REG_47, (uint16_t)(0x6040u | ((uint16_t)af << 8)));
    bk_set_reg_bits(0x48, 0x000Fu, 8u); /* AF DAC gain */
}

/* AFC: level 0..8, 0 — выключен (как BK4819_SetAFC в rt880-fw). Бит 4 —
 * disable; при уровне 1..8 в битах 11..13 лежит 8-level. */
static void bk_afc_apply(uint8_t level)
{
    if (level > BK_AFC_MAX) {
        level = BK_AFC_MAX;
    }
    if (level) {
        bk_set_reg_bits(REG_73, (1u << 4) | (7u << 11),
                        (uint16_t)((8u - level) << 11));
    } else {
        bk_set_reg_bits(REG_73, 1u << 4, 1u << 4);
    }
}


/* AF response (EQ), таблицы 1:1 из rt880-fw/k1-fw. */
static const uint16_t AF_3K[9] = {
    0xDA00, 0xE800, 0xF200, 0xFA02, 0xF50B, 0xE61C, 0xDF22, 0xD42D, 0xCC35,
};
static const uint16_t AF_300_D1[9] = {
    0x94A9, 0x935A, 0x920B, 0x91C1, 0x9009, 0x8F90, 0x8F46, 0x8ED8, 0x8D8F,
};
static const uint16_t AF_300_D2[9] = {
    0x2EEE, 0x2EFF, 0x3010, 0x3040, 0x31A9, 0x31F3, 0x31E7, 0x3232, 0x3359,
};

void bk_apply_af_eq_rx(uint8_t g300, uint8_t g3k)
{
    if (g300 > 8u) g300 = 8u;
    if (g3k > 8u) g3k = 8u;
    bk_write_reg(0x54, AF_300_D1[g300]);
    bk_write_reg(0x55, AF_300_D2[g300]);
    bk_write_reg(0x75, AF_3K[g3k]);
}

void bk_apply_af_eq_tx(uint8_t g300, uint8_t g3k)
{
    if (g300 > 8u) g300 = 8u;
    if (g3k > 8u) g3k = 8u;
    bk_write_reg(0x44, AF_300_D1[g300]);
    bk_write_reg(0x45, AF_300_D2[g300]);
    if (g3k != 4u) {
        bk_write_reg(0x74, AF_3K[g3k]);
    }
}

void bk_set_mic(uint8_t mic)
{
    if (mic > 32u) mic = 32u;
    bk_write_reg(0x7D, (uint16_t)(0xE940u | mic));
}

void bk_set_afc(uint8_t level)
{
    if (level > BK_AFC_MAX) {
        level = BK_AFC_MAX;
    }
    s_afc_user = (int8_t)level;
    bk_afc_apply(level);
}

uint8_t bk_get_afc(void)
{
    uint16_t r = bk_read_reg_cfg(REG_73);
    if (!(r & (1u << 4))) {
        return (uint8_t)(8u - ((r >> 11) & 7u));
    }
    return 0u;
}

void bk_set_bw(uint8_t bw)
{
    static const uint8_t rf[BK_BW_COUNT] = {0, 1, 1, 3, 1, 2, 3, 4, 5, 7};
    static const uint8_t wb[BK_BW_COUNT] = {0, 0, 1, 2, 1, 2, 2, 3, 4, 6};
    static const uint8_t af[BK_BW_COUNT] = {1, 2, 0, 3, 0, 0, 7, 6, 5, 4};
    static const uint8_t bs[BK_BW_COUNT] = {1, 1, 0, 0, 2, 2, 2, 2, 2, 2};

    if (bw >= BK_BW_COUNT) {
        return;
    }
    /* Узкие полосы (<12 кГц) включают boost, как SetFilterBandwidth. */
    bool boost = bw < 4u;
    bk_write_reg(REG_43, (uint16_t)((rf[bw] << 12) | (wb[bw] << 9) |
                                    (af[bw] << 6) | (bs[bw] << 4) |
                                    (1u << 3) | (boost ? (1u << 2) : 0u)));
}

void bk_set_gain(uint8_t index)
{
    if (index >= BK_GAIN_COUNT) {
        index = 0u;
    }
    s_gain_index = index;
}

uint8_t bk_gain_index(void)
{
    return s_gain_index;
}

uint8_t bk_gain_db(uint8_t index)
{
    return index < BK_GAIN_COUNT ? GAIN_DB[index] : 0u;
}

void bk_set_fm(void)
{
    bk_agc(true);
    bk_set_af(AF_FM);
    bk_afc_apply(s_afc_user >= 0 ? (uint8_t)s_afc_user : 8u);
    /* 10 кГц, boost; как SetFilterBandwidth(BW_10k) в s0v4 */
    bk_write_reg(REG_43, (3u << 12) | (2u << 9) | (3u << 6) | (2u << 4) |
                             (1u << 3) | (1u << 2));
}

void bk_set_am(void)
{
    bk_agc(false);
    bk_set_af(AF_AM);
    bk_afc_apply(s_afc_user >= 0 ? (uint8_t)s_afc_user : 0u);
    /* 6 кГц */
    bk_write_reg(REG_43, (7u << 12) | (6u << 9) | (4u << 6) | (2u << 4) |
                             (1u << 3) | (1u << 2));
}

/* Вход в TX: последовательность стока RT-860 (0x080039D4 + EnterTxMode
 * 0x08003988, 1:1 как BK4819_EnableTX в rt890) и Radio_TxStart из rt880-fw.
 * Частота должна быть уже записана (bk_tune). conn — биты разъёма REG33
 * (0x20 — A1/основной, 0x04 — A2/средний), power — 6-битный код мощности,
 * dev — девиация REG40 из калибровки W25Q. */
void bk_tx_on(uint16_t conn, uint8_t power, uint16_t dev)
{
    /* Фильтры снять, разъём выставить — как сток. Кэш REG33 инвалидируем,
     * чтобы bk_write_rf после TX восстановил RX-биты. */
    s_rf_written = 0xFFFFu;
    bk_write_reg(REG_33, (uint16_t)(BK_RX_ENABLE | (conn & (BK_CONN_A | BK_CONN_B))));
    bk_set_af(AF_FM);
    /* AFC выключен на время TX (сток 0x08003908(1)). */
    bk_set_reg_bits(0x73, (1u << 4), (1u << 4));
    /* VCO option 0 как rt880-fw; REG40 — девиация (сток 0x080030DC). */
    bk_write_reg(0x51, 0x0000u);
    bk_write_reg(0x71, 0x68DCu);
    bk_set_reg_bits(0x31, 0x0002u, 0u);
    bk_write_reg(0x40, dev);
    bk_write_reg(0x37, 0x1D0Fu);
    delay_ms(10);
    bk_write_reg(0x52, 0x028Fu);
    bk_write_reg(REG_30, REG30_CAL);
    bk_write_reg(REG_30, 0xC1FEu); /* TX DSP + MIC ADC */
    /* Мощность последней, как txPowerRegister стока (0x08003658). */
    bk_write_reg(0x36, (uint16_t)(((uint16_t)(power & 0x3Fu) << 10) |
                                  0x007Fu | (power ? 0x0080u : 0u)));
}

void bk_tx_off(void)
{
    bk_write_reg(0x36, 0x0000u);
    bk_write_reg(REG_30, 0x0000u);
    /* RX восстанавливает radio_apply(): фильтры, FM, частота, звук. */
}

uint16_t bk_rssi(void)
{
    return bk_read_reg(REG_67) & 0x1FFu;
}

uint8_t bk_noise(void)
{
    return (uint8_t)(bk_read_reg(REG_65) & 0x7Fu);
}

uint8_t bk_snr(void)
{
    return (uint8_t)(bk_read_reg(0x61u) & 0xFFu);
}

static void bk_write_rf(void)
{
    const uint16_t f_all = BK_FILTER_HF | BK_FILTER_VHF | BK_FILTER_UHF |
                           BK_FILTER_800;
    const uint16_t c_all = BK_CONN_A | BK_CONN_B;
    uint16_t bits = (uint16_t)(BK_RX_ENABLE | (s_filter & f_all) |
                               (s_conn & c_all));
    if (bits == s_rf_written) {
        return; /* в скане фильтр/разъём не меняются — не шлём REG33 зря */
    }
    s_rf_written = bits;
    bk_write_reg(REG_33, bits);
}

void bk_select_filter(uint16_t bits)
{
    const uint16_t all = BK_FILTER_HF | BK_FILTER_VHF | BK_FILTER_UHF |
                         BK_FILTER_800;
    s_filter = (uint16_t)((s_filter & (uint16_t)~all) | (bits & all));
    bk_write_rf();
}

void bk_select_conn(uint16_t bits)
{
    s_conn = (uint16_t)(bits & (BK_CONN_A | BK_CONN_B));
    bk_write_rf();
}

uint16_t bk_filter(void)
{
    return (uint16_t)(s_filter & (BK_FILTER_HF | BK_FILTER_VHF |
                                  BK_FILTER_UHF | BK_FILTER_800));
}

void bk_fc_start(uint8_t time_code, uint16_t threshold)
{
    bk_write_reg(REG_32,
                 (uint16_t)(((uint16_t)time_code << 14) | (threshold & 0x3FFFu) |
                            1u));
}

void bk_fc_stop(void)
{
    bk_write_reg(REG_32, 0x0244u);
}

bool bk_fc_result(uint32_t *f10)
{
    uint16_t high = bk_read_reg(REG_0D);
    if (high & 0x8000u) {
        return false;
    }
    uint16_t low = bk_read_reg(REG_0E);
    *f10 = ((uint32_t)(high & 0x7FFu) << 16) | low;
    return true;
}
