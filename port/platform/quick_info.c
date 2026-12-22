/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port, after Holyland's. */
/* A quick save's block about itself (port/include/port/quick_info.h): byte by byte, never as a C struct */
#include <string.h>

#include "port/quick_info.h"

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_float(uint8_t *p, float f) {
    uint32_t bits;

    memcpy(&bits, &f, sizeof(bits));
    put32(p, bits);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float get_float(const uint8_t *p) {
    uint32_t bits = get32(p);
    float f;

    memcpy(&f, &bits, sizeof(f));
    return f;
}

void port_quick_info_pack(uint8_t *p, const PortQuickInfo *info) {
    memset(p, 0, PORT_QUICK_INFO_SIZE);
    put32(p, (uint32_t)(uint64_t)info->time);
    put32(p + 4, (uint32_t)((uint64_t)info->time >> 32));
    put32(p + 8, (uint32_t)info->stage);
    put_float(p + 12, info->position[0]);
    put_float(p + 16, info->position[1]);
    put_float(p + 20, info->position[2]);
    put_float(p + 24, info->rotation[0]);
    put_float(p + 28, info->rotation[1]);
    put32(p + 32, (uint32_t)info->level);
    put32(p + 36, (uint32_t)info->hp);
    put32(p + 40, (uint32_t)info->hp_max);
    put32(p + 44, (uint32_t)info->mp);
    put32(p + 48, (uint32_t)info->mp_max);
    put32(p + 52, info->clock);
    memcpy(p + 56, info->place, PORT_QUICK_PLACE);
}

void port_quick_info_unpack(const uint8_t *p, uint32_t size, PortQuickInfo *info) {
    memset(info, 0, sizeof(*info));
    if (size < PORT_QUICK_INFO_SIZE_MIN) {
        return;
    }
    info->time = (int64_t)((uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32);
    info->stage = (int32_t)get32(p + 8);
    info->position[0] = get_float(p + 12);
    info->position[1] = get_float(p + 16);
    info->position[2] = get_float(p + 20);
    info->rotation[0] = get_float(p + 24);
    info->rotation[1] = get_float(p + 28);
    info->level = (int32_t)get32(p + 32);
    info->hp = (int32_t)get32(p + 36);
    info->hp_max = (int32_t)get32(p + 40);
    info->mp = (int32_t)get32(p + 44);
    info->mp_max = (int32_t)get32(p + 48);
    info->clock = get32(p + 52);
    memcpy(info->place, p + 56, PORT_QUICK_PLACE);
    info->place[PORT_QUICK_PLACE - 1] = 0;
}
