/* The game's save data as one image (port/include/port/save_data.h). */
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/core.h"
#include "game/save.h"
#include "game/ui.h"
#include "port/save_data.h"

#define STAGES 100      /* stage_params */
#define AREA_NAMES 36   /* area_names */
#define TITLE_READ 0x104 /* what the game reads of icon.sys */

_Static_assert(sizeof(SavePackBuffer) == PORT_SAVE_BYTES, "the save image is not the PS2's");

/* The checksum, at the start of the bytes that the game leaves zero (SavePackBuffer's pad_D470) */
typedef struct {
    char mark[4]; /* "ERPC": there is one */
    u32 crc;      /* of the image before it */
} Seal;
#define SEAL_AT offsetof(SavePackBuffer, pad_D470)

/* CRC-32, as PNG's */
static u32 crc_of(const u8 *bytes, size_t count) {
    u32 crc = 0xFFFFFFFFu;

    for (size_t i = 0; i < count; i++) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

void port_save_seal(void *image) {
    Seal seal = {{'E', 'R', 'P', 'C'}, crc_of(image, SEAL_AT)};

    memcpy((u8 *)image + SEAL_AT, &seal, sizeof(seal));
}

int port_save_intact(const void *image) {
    const SavePackBuffer *pack = image;
    CameraAnchor anchor;
    Seal seal;

    memcpy(&seal, (const u8 *)image + SEAL_AT, sizeof(seal));
    if (memcmp(seal.mark, "ERPC", sizeof(seal.mark)) == 0 && seal.crc != crc_of(image, SEAL_AT)) {
        return 0;
    }
    memcpy(&anchor, pack->camera_anchor, sizeof(anchor));
    return pack->valid == 1 && anchor.active_flag >= 0 && anchor.active_flag < STAGES;
}

int port_save_title_good(const char *title, int bytes) {
    /* (letters of the Shift JIS title: the slot, the level's two digits; then the place's number) */
    int number = title[0x1F] - 0x4F, tens = title[0x27] - 0x4F, ones = title[0x29] - 0x4F, area = title[0x3F];

    return bytes == TITLE_READ && number >= 1 && number <= 8 && tens >= 0 && tens <= 9 && ones >= 0 && ones <= 9 &&
           area >= 0 && area < AREA_NAMES;
}

int port_save_whole(const void *image, const void *icon_sys) {
    return port_save_intact(image) && port_save_title_good((const char *)icon_sys + offsetof(sceMcIconSys, TitleName), TITLE_READ);
}

const char *port_save_place(int area) {
    return area >= 0 && area < AREA_NAMES ? area_names[area] : "";
}
