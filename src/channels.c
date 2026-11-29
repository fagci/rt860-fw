#include "channels.h"

#include "radio.h"
#include "w25q.h"

#define CH_BASE        0x004000u
#define CH_BANK_STRIDE 0x00C000u
#define CH_SLOT_COUNT  1024u
#define CH_SLOT_SIZE   0x0030u
#define CH_SLOT_FREQ   0x0006u
#define CH_SLOT_TONE_TX 0x000Eu
#define CH_SLOT_FLAGS  0x0010u
#define CH_SLOT_NAME   0x0020u

#define CH_ZONE_BASE   0x01C000u
#define CH_ZONE_STRIDE 0x020000u
#define CH_ZONE_NAME   0x0004u
#define CH_ZONE_IDS    0x0014u
#define CH_ZONE_ID_MAX 246u

#define CH_F_MIN 15300u
#define CH_F_MAX 134000000u

static uint16_t s_slots[CH_SLOT_COUNT];
static uint16_t s_count;
static uint8_t s_area;
static char s_zone[CH_NAME_LEN + 1u];

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void copy_name(const uint8_t *src, char *dst)
{
    uint8_t n = 0u;

    while (n < CH_NAME_LEN && src[n] != 0u && src[n] != 0xFFu) {
        uint8_t c = src[n];
        dst[n] = (c >= 32u && c < 127u) ? (char)c : ' ';
        n++;
    }
    while (n && dst[n - 1u] == ' ') {
        n--;
    }
    dst[n] = 0;
}

static bool read_slot(uint16_t slot, Channel *out)
{
    uint8_t raw[CH_SLOT_SIZE];

    if (slot >= CH_SLOT_COUNT || !w25q_present()) {
        return false;
    }
    w25q_read(CH_BASE + (uint32_t)s_area * CH_BANK_STRIDE +
                  (uint32_t)slot * CH_SLOT_SIZE,
              raw, sizeof(raw));

    if (raw[0] == 0xFFu && raw[1] == 0xFFu && raw[2] == 0xFFu &&
        raw[3] == 0xFFu) {
        return false;
    }
    uint32_t f10 = le32(&raw[CH_SLOT_FREQ]);
    if (f10 < CH_F_MIN || f10 > CH_F_MAX) {
        return false;
    }

    if (out) {
        out->slot = slot;
        out->f10 = f10;
        out->tone_rx = (uint16_t)(raw[4] | ((uint16_t)raw[5] << 8));
        out->tone_tx = (uint16_t)(raw[CH_SLOT_TONE_TX] |
                                  ((uint16_t)raw[CH_SLOT_TONE_TX + 1u] << 8));
        out->flags = raw[CH_SLOT_FLAGS];
        copy_name(&raw[CH_SLOT_NAME], out->name);
    }
    return true;
}

static bool in_list(uint16_t slot)
{
    for (uint16_t i = 0; i < s_count; i++) {
        if (s_slots[i] == slot) {
            return true;
        }
    }
    return false;
}

static void build_from_zone(void)
{
    uint8_t zone[CH_ZONE_IDS + CH_ZONE_ID_MAX * 2u];
    uint32_t base = CH_ZONE_BASE + (uint32_t)s_area * CH_ZONE_STRIDE;

    w25q_read(base, zone, sizeof(zone));
    copy_name(&zone[CH_ZONE_NAME], s_zone);

    for (uint16_t i = 0; i < CH_ZONE_ID_MAX && s_count < CH_SLOT_COUNT; i++) {
        uint16_t slot = (uint16_t)(zone[CH_ZONE_IDS + i * 2u] |
                                   ((uint16_t)zone[CH_ZONE_IDS + i * 2u + 1u]
                                    << 8));
        if (slot >= CH_SLOT_COUNT || in_list(slot)) {
            continue;
        }
        if (read_slot(slot, NULL)) {
            s_slots[s_count++] = slot;
        }
    }
}

static void build_from_bank(void)
{
    for (uint16_t slot = 0; slot < CH_SLOT_COUNT; slot++) {
        if (read_slot(slot, NULL)) {
            s_slots[s_count++] = slot;
        }
    }
}

static uint16_t build(void)
{
    s_count = 0u;
    s_zone[0] = 0;
    if (!w25q_present()) {
        return 0u;
    }

    build_from_zone();
    if (!s_count) {
        build_from_bank();
    }
    if (!s_zone[0]) {
        copy_name((const uint8_t *)"ZONE-001", s_zone);
    }
    return s_count;
}

void chan_init(void)
{
    s_area = CH_AREA_A;
    (void)build();
}

uint8_t chan_area(void)
{
    return s_area;
}

const char *chan_area_name(void)
{
    return s_area == CH_AREA_B ? "B" : "A";
}

uint16_t chan_area_set(uint8_t area)
{
    if (area >= CH_AREA_COUNT) {
        return s_count;
    }
    s_area = area;
    return build();
}

uint16_t chan_count(void)
{
    return s_count;
}

const char *chan_zone_name(void)
{
    return s_zone;
}

bool chan_get(uint16_t index, Channel *out)
{
    if (index >= s_count) {
        return false;
    }
    return read_slot(s_slots[index], out);
}

bool chan_apply(uint16_t index)
{
    Channel ch;

    if (!chan_get(index, &ch)) {
        return false;
    }
    radio_tune(ch.f10, false);
    vfos[active_vfo].manual = 0u;
    radio_apply();
    return true;
}
