#include "w25q.h"

#include "hal.h"

#define SPI_CR1_MSTR (1u << 2)
#define SPI_CR1_BR_1 (1u << 3)
#define SPI_CR1_SPE  (1u << 6)
#define SPI_CR1_SSI  (1u << 8)
#define SPI_CR1_SSM  (1u << 9)

#define SPI_SR_RXNE (1u << 0)
#define SPI_SR_TXE  (1u << 1)
#define SPI_SR_BSY  (1u << 7)

#define W25Q_CMD_WRITE_ENABLE 0x06u
#define W25Q_CMD_READ_STATUS  0x05u
#define W25Q_CMD_READ_DATA    0x03u
#define W25Q_CMD_PAGE_PROGRAM 0x02u
#define W25Q_CMD_SECTOR_ERASE 0x20u
#define W25Q_CMD_JEDEC_ID     0x9Fu
#define W25Q_CMD_RELEASE_PD   0xABu

typedef struct {
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t SR;
    volatile uint32_t DR;
    volatile uint32_t CRCPR;
    volatile uint32_t RXCRCR;
    volatile uint32_t TXCRCR;
    volatile uint32_t I2SCFGR;
    volatile uint32_t I2SPR;
} SpiRegs;

#define SPI1 ((SpiRegs *)0x40013000u)

static bool s_ready;
static bool s_present;
static uint32_t s_jedec;
static uint32_t s_size;

static uint8_t spi_xfer(uint8_t out)
{
    uint32_t guard = 100000u;
    while (!(SPI1->SR & SPI_SR_TXE)) {
        if (--guard == 0u) {
            return 0xFFu;
        }
    }

    *(volatile uint8_t *)&SPI1->DR = out;

    guard = 100000u;
    while (!(SPI1->SR & SPI_SR_RXNE)) {
        if (--guard == 0u) {
            return 0xFFu;
        }
    }
    return *(volatile uint8_t *)&SPI1->DR;
}

static void cs_low(void)
{
    gpio_clr(GPIOA, 15);
}

static void cs_high(void)
{
    gpio_set(GPIOA, 15);
}

static void spi_init(void)
{
    RCC_IOPENR |= PIN(0) | PIN(1);
    RCC_APBENR2 |= PIN(12);
    RCC_APBRSTR2 |= PIN(12);
    RCC_APBRSTR2 &= ~PIN(12);

    /* PB3/PB4/PB5 = AF0 (SPI1). */
    GPIOB->AFRL &= ~(0xFFFu << 12);
    gpio_mode(GPIOB, 3, PIN_MODE_AF);
    gpio_mode(GPIOB, 4, PIN_MODE_AF);
    gpio_mode(GPIOB, 5, PIN_MODE_AF);
    gpio_pull(GPIOB, 3, PIN_PULL_NONE);
    gpio_pull(GPIOB, 4, PIN_PULL_UP);
    gpio_pull(GPIOB, 5, PIN_PULL_NONE);
    gpio_speed(GPIOB, 3, PIN_SPEED_HIGH);
    gpio_speed(GPIOB, 4, PIN_SPEED_HIGH);
    gpio_speed(GPIOB, 5, PIN_SPEED_HIGH);

    gpio_mode(GPIOA, 15, PIN_MODE_OUTPUT);
    gpio_pull(GPIOA, 15, PIN_PULL_NONE);
    gpio_speed(GPIOA, 15, PIN_SPEED_HIGH);
    cs_high();

    SPI1->CR1 = 0u;
    SPI1->CR2 = 0u;
    SPI1->CR1 = SPI_CR1_MSTR | SPI_CR1_BR_1 | SPI_CR1_SSM |
                SPI_CR1_SSI | SPI_CR1_SPE;
}

static uint32_t read_jedec(void)
{
    cs_low();
    spi_xfer(W25Q_CMD_JEDEC_ID);
    uint32_t id = spi_xfer(0xFFu);
    id |= (uint32_t)spi_xfer(0xFFu) << 8;
    id |= (uint32_t)spi_xfer(0xFFu) << 16;
    cs_high();
    return id;
}

static void release_power_down(void)
{
    cs_low();
    spi_xfer(W25Q_CMD_RELEASE_PD);
    cs_high();
    delay_us(10u);
}

uint8_t w25q_status(void)
{
    cs_low();
    spi_xfer(W25Q_CMD_READ_STATUS);
    uint8_t status = spi_xfer(0xFFu);
    cs_high();
    return status;
}

static bool wait_ready(uint32_t timeout_ms)
{
    uint32_t start = millis();
    while (w25q_status() & 0x01u) {
        if ((uint32_t)(millis() - start) >= timeout_ms) {
            return false;
        }
    }
    return true;
}

static void write_enable(void)
{
    cs_low();
    spi_xfer(W25Q_CMD_WRITE_ENABLE);
    cs_high();
}

bool w25q_init(void)
{
    if (s_ready) {
        return s_present;
    }

    spi_init();
    release_power_down();

    s_jedec = read_jedec();
    uint8_t capacity = (uint8_t)(s_jedec >> 16);
    if (s_jedec != 0u && s_jedec != 0xFFFFFFu &&
        capacity >= 0x10u && capacity <= 0x1Au) {
        s_size = 1u << capacity;
        s_present = true;
    } else {
        s_size = 0u;
        s_present = false;
    }

    s_ready = true;
    return s_present;
}

bool w25q_present(void)
{
    return s_present;
}

uint32_t w25q_jedec(void)
{
    return s_jedec;
}

uint32_t w25q_size(void)
{
    return s_size;
}

void w25q_read(uint32_t addr, void *dst, uint32_t len)
{
    if (!s_present || addr >= s_size) {
        return;
    }
    if (len > s_size - addr) {
        len = s_size - addr;
    }

    uint8_t *p = (uint8_t *)dst;
    cs_low();
    spi_xfer(W25Q_CMD_READ_DATA);
    spi_xfer((uint8_t)(addr >> 16));
    spi_xfer((uint8_t)(addr >> 8));
    spi_xfer((uint8_t)addr);
    while (len--) {
        *p++ = spi_xfer(0xFFu);
    }
    cs_high();
}

bool w25q_write(uint32_t addr, const void *src, uint32_t len)
{
    if (!s_present || addr >= s_size) {
        return false;
    }
    if (len > s_size - addr) {
        len = s_size - addr;
    }

    const uint8_t *p = (const uint8_t *)src;
    while (len) {
        uint32_t page = 256u - (addr & 0xFFu);
        uint32_t n = len < page ? len : page;

        write_enable();
        cs_low();
        spi_xfer(W25Q_CMD_PAGE_PROGRAM);
        spi_xfer((uint8_t)(addr >> 16));
        spi_xfer((uint8_t)(addr >> 8));
        spi_xfer((uint8_t)addr);
        for (uint32_t i = 0u; i < n; i++) {
            spi_xfer(p[i]);
        }
        cs_high();
        if (!wait_ready(1000u)) {
            return false;
        }

        p += n;
        addr += n;
        len -= n;
    }
    return true;
}

bool w25q_erase_sector(uint32_t addr)
{
    if (!s_present || addr >= s_size) {
        return false;
    }

    addr &= ~0xFFFu;
    write_enable();
    cs_low();
    spi_xfer(W25Q_CMD_SECTOR_ERASE);
    spi_xfer((uint8_t)(addr >> 16));
    spi_xfer((uint8_t)(addr >> 8));
    spi_xfer((uint8_t)addr);
    cs_high();
    return wait_ready(1000u);
}
