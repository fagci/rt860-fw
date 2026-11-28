# RT-860: пины (по анализу прошивки V1.09 + живая проверка)

Это статический разбор плюс проверка на живом радио: номера и функции выведены
из кода прошивки и даташита MCU, а не из фото платы. Где уверенность не 100%,
стоит пометка. Перед прозвонкой питание радио выключить, лучше снять
аккумулятор. Машинно-читаемая версия — `pins.csv`.

**Важное исправление:** раньше LCD и BK4819 были перепутаны. LCD сидит на
`PB11..PB15` (плюс подсветка `PA5`), а 3-wire на `PC13/PC14/PC15` — это,
вероятно, BK4819 RF. Причина: в стоковом коде LCD — это
`lcd_set_pos @0x08010634`, `lcd_send_cmd @0x0801065C`,
`lcd_write_col @0x080106F4` (GPIOB), а `0x08014F68`/`0x0801428C` на
PC13/PC14/PC15 — отдельный 3-wire с 8-битным кодом и 16-битным словом.

## MCU

**PY32F040** (Puya, Cortex-M0+, LQFP64), 128 КиБ flash, 16 КиБ SRAM,
HSI до 24 МГц. Подтверждено маркировкой и даташитом PY32F040-E V1.2.

- RCC `0x40021000` (IOPENR `+0x34`, APBENR1/2 `+0x3C/+0x40`),
  FLASH `0x40022000`, GPIO `0x50000000/0x400/0x800/0x1400` (A/B/C/F).
- USART1 `0x40013800`, USART2 `0x40004400`, SPI1 `0x40013000`,
  I2C1 `0x40005400`, TIM1 `0x40012C00`, TIM3 `0x40000400`,
  TIM14 `0x40002000`.
- Системная частота: код `0x08002364` считает от `0x016E3600` = 24 МГц.
- SRAM 16 КиБ (`0x20000000..0x20003FFF`), flash 128 КиБ
  (`0x08000000..0x0801FFFF`): 8 КиБ загрузчик + 120 КиБ приложение.
- Номера выводов ниже — LQFP64 по даташиту PY32F040-E.

## Ключевые пины

| MCU pin | Порт | Что в прошивке | Куда идёт / примечание |
|---:|---|---|---|
| 1 | PF9 | GPIO out, начально 1 | неизвестный управляющий выход (не подсветка) |
| 2 | PC13 | 3-wire clock bit-bang | вероятно BK4819 SCK |
| 3 | PC14 | 3-wire CS bit-bang | вероятно BK4819 SCN (CS) |
| 4 | PC15 | 3-wire data bit-bang | вероятно BK4819 SDATA |
| 6 | PF1 | GPIO out, 0→1 перед FM | **SI4732 RST/enable (active high, проверено)** |
| 47 | PF5 | GPIO out | управление/скан (?) |
| 21 | PA5 | GPIO out / PWM, active high | **подсветка LCD (проверено)** |
| 22 | PA6 | GPIO out, начально 0 | front-end/PA (?) |
| 30 | PB11 | GPIO out, импульс reset | **LCD RESET (active low)** |
| 33 | PB12 | GPIO out | **LCD CS / latch** |
| 34 | PB13 | GPIO out | **LCD CLK** |
| 35 | PB14 | GPIO out | **LCD RS/DC (0=cmd, 1=data)** |
| 36 | PB15 | GPIO out | **LCD DATA** |
| 42 | PA9 | USART1_TX, AF1 | CPS/обновление |
| 43 | PA10 | USART1_RX, AF1 | CPS/обновление |
| 45 | PA12 | GPIO out | TX/RX/PA (?) |
| 46 | PA13 | GPIO out (SWDIO) | LED (?) — SWD может быть занят |
| 49 | PA14 | GPIO out (SWCLK) | LED (?) — SWD может быть занят |
| 50 | PA15 | GPIO out, CS SPI-flash | W25Q /CS |
| 55 | PB3 | SPI1_SCK, AF0 | W25Q CLK |
| 56 | PB4 | SPI1_MISO, AF0 | W25Q DO |
| 57 | PB5 | SPI1_MOSI, AF0 | W25Q DI |
| 61 | PB8 | I2C1_SCL, AF1, open-drain | SI4732 SCL |
| 62 | PB9 | I2C1_SDA, AF1, open-drain | SI4732 SDA |
| 17 | PA3 | USART2_RX, AF1 | GPS TX → MCU |

ADC/клавиши (tentative): `PA0` (14), `PA1` (15), `PA2` (16), `PA7` (23) —
analog; `PA8` (41), `PA11` (44), `PB0` (26), `PB1` (27), `PB2` (28),
`PB10` (29), `PF0` (5) — входы с pull-up/pull-down.

## LCD — 128×64, UC1701/ST7565-класс (проверено)

| MCU pin | MCU | Сигнал |
|---:|---|---|
| 30 | PB11 | RESET (active low) |
| 33 | PB12 | CS / latch |
| 34 | PB13 | CLK |
| 35 | PB14 | RS / DC (0=command, 1=data) |
| 36 | PB15 | DATA |
| 21 | PA5 | подсветка (active high) |

Протокол (по стоковому коду `0x08010588`, `0x08010634`, `0x0801065C`,
`0x080106F4`):

- команды: RS=0, 8 бит MSB-first;
- данные: RS=1, 8 бит **LSB-first**, один байт = вертикальная полоска 8
  пикселей (bit0 = верх);
- позиция: `0xB7 - page` (page 0..7), затем `0x10 | (col >> 4)` и
  `col & 0x0F` (col 0..127);
- init: `0xE2, 0x2C, 0x2E, 0x2F, 0x25, 0x81, contrast, 0xA2, 0xC8, 0xA0,
  0x40, 0xB0, 0xA6, 0xAF`;
- рабочий контраст на этом экземпляре — `0x14` (0x20 — почти всё чёрное).

Демо: `firmware/display/` — очистка и текст «RT-860» (5×7, column-major,
LSB=top). Проверено на живом RT-860 2026-11-27.

## BK4819 — RF-трансивер (tentative)

3-wire на **PC13/PC14/PC15** (раньше эти пины ошибочно считались LCD):

| MCU pin | MCU | Сигнал |
|---:|---|---|
| 2 | PC13 | SCK |
| 3 | PC14 | SCN/CS |
| 4 | PC15 | SDATA |

Функции: `0x08014F68` — запись `cmd + 16-bit`, `0x0801428C` — побитовая
передача, `0x08014224` — чтение 16 бит. Команды `0x10..0x14`, `0x47`, `0x49`,
`0x7B` и т.п. похожи на регистровый интерфейс RF-чипа. Точную привязку
подтвердить прозвонкой/даташитом.

## SI4732 — AM/FM/SSB-приёмник (I2C, проверено)

Не BK1080: в стоке аппаратный I2C1 и адрес **0x22** (7-bit `0x11`, функция
`0x08015b64`). Перед инициализацией `PF1` поднимается (0→1), при уходе с FM
снова 0 (`0x0800beec`) — это reset/enable чипа.

| MCU pin | MCU | Сигнал |
|---:|---|---|
| 61 | PB8 | SCL |
| 62 | PB9 | SDA |
| 6 | PF1 | RST/enable (active high) |

Демо: `firmware/si4732/` — probe `0x11`, POWER_UP FM, GET_REV, скан
87.5–108 МГц, звук на PA6. Проверено на живом RT-860 2026-11-28.

## W25Qxx — SPI NOR flash

SPI1, команды `0x06/0x05/0x03/0x02/0x20` (write enable/status/read/page
program/sector erase), 4-КиБ сектора; адреса доходят до `0x126000`, т.е.
нужен минимум 2 МиБ — вероятно **W25Q16/W25Q32/W25Q64** (SOIC-8).

| MCU pin | MCU | W25Q SOIC-8 pin | Сигнал |
|---:|---|---:|---|
| 50 | PA15 | 1 | /CS |
| 56 | PB4 | 2 | DO/IO1 |
| — | — | 3 | /WP (на плате, вероятно, к VCC) |
| — | GND | 4 | GND |
| 57 | PB5 | 5 | DI/IO0 |
| 55 | PB3 | 6 | CLK |
| — | — | 7 | /HOLD (на плате, вероятно, к VCC) |
| — | 3.3 V | 8 | VCC |

## GPS

| MCU pin | MCU | Сигнал |
|---:|---|---|
| 17 | PA3 | USART2_RX ← TX модуля GPS |

USART2_TX (PA2) не сконфигурирован — PA2 аналоговый вход ADC. GPS подключён
только на приём NMEA.

## CPS / обновление

| MCU pin | MCU | Сигнал |
|---:|---|---|
| 42 | PA9 | USART1_TX |
| 43 | PA10 | USART1_RX |

Стоковый апдейтер работает 115200 8N1 по этому же порту (загрузчик).

## Где это видно в прошивке

| Адрес | Что |
|---|---|
| `0x0800C078` | board-init: маски и режимы GPIO |
| `0x0800B118` | SPI1 init на PB3/PB4/PB5 (AF0) |
| `0x0801A324` | драйвер SPI-flash (CS `PA15`) |
| `0x080155F8` | I2C1 init на PB8/PB9 (AF1, open-drain) |
| `0x08010588` | LCD init (reset PB11 + команды) |
| `0x08010634` | `lcd_set_pos(page, col)` |
| `0x0801065C` | `lcd_send_cmd(byte)` (RS=0, MSB-first) |
| `0x080106F4` | `lcd_write_col(byte)` (RS=1, LSB-first) |
| `0x08014F68`, `0x0801428C` | 3-wire на PC13/PC14/PC15 (вероятно BK4819) |
| `0x08019D39` | USART1 IRQ (CPS/update) |
| `0x08019F99` | USART2 IRQ (GPS NMEA, `$`) |
| `0x08002230` | ADC init (PA0/PA1/PA2/PA7 analog) |

## Как проверять

1. Выключить радио, снять питание.
2. Прозвонить MCU-pin → вывод чипа (continuity) по таблицам выше.
3. Проверить маркировку: BK4819 (QFN32), SI4732 (SSOP-24),
   W25Qxx (SOIC-8), контроллер LCD на шлейфе.
4. Для LCD: `PB11..PB15` + `PA5`, контраст `0x14` (см. `firmware/display/`).
5. Если нужен дамп загрузчика: SWD на `PA13/PA14` может быть занят GPIO/LED;
   пробовать под reset или читать через bootloader-протокол.
