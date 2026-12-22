/* The disc's check (port/include/port/disc_check.h). After Holyland's port/platform/disc_check.cpp. */
#include "port/disc_check.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "port/disc_image.h"
#include "port/iso9660.h"

#define OUR_BOOT "SLUS_200.15"

typedef struct {
    int found;
    uint32_t lsn, size;
    uint32_t end; /* the sector after the last file's */
} SystemCnf;

static void look(void *context, const char *path, uint32_t lsn, uint32_t size) {
    static const char name[] = "\\SYSTEM.CNF";
    SystemCnf *cnf = context;
    uint32_t end = lsn + size / DISC_IMAGE_SECTOR_SIZE + (size % DISC_IMAGE_SECTOR_SIZE != 0);
    size_t i = 0;

    if (end > cnf->end) {
        cnf->end = end;
    }
    while (name[i] != 0 && toupper((unsigned char)path[i]) == name[i]) {
        i++;
    }
    if (name[i] == 0 && path[i] == 0) {
        cnf->found = 1;
        cnf->lsn = lsn;
        cnf->size = size;
    }
}

/* "BOOT2 = cdrom0:\SLUS_200.15;1" -> "SLUS_200.15"; "" when there is no such line */
static void booted(const char *text, char *out, size_t size) {
    const char *at = strstr(text, "BOOT2");
    size_t n = 0;

    if (at != NULL) {
        at = strchr(at, '=');
    }
    if (at != NULL) {
        size_t line = strcspn(at, "\r\n");

        for (size_t i = 1; i < line && at[i] != ';'; i++) {
            if (at[i] == '\\' || at[i] == '/' || at[i] == ':') {
                n = 0;
            } else if (isalnum((unsigned char)at[i]) || at[i] == '_' || at[i] == '.' || at[i] == '-') {
                if (n + 1 < size) {
                    out[n++] = (char)toupper((unsigned char)at[i]);
                }
            }
        }
    }
    out[n] = 0;
}

static const char *check_image(DiscImage *image) {
    static char why[160];
    char text[DISC_IMAGE_SECTOR_SIZE + 1], boot[32];
    SystemCnf cnf = {0, 0, 0, 0};
    uint32_t sectors;

    if (iso9660_list(image, &sectors, look, &cnf) != ISO9660_OK) {
        return "That file is not a disc image this can read (an .iso or a .chd), or it is damaged.";
    }
    if (!cnf.found || disc_image_read(image, cnf.lsn, 1, text) != 1) {
        return "That is not a PlayStation 2 game's disc.";
    }
    text[cnf.size < DISC_IMAGE_SECTOR_SIZE ? cnf.size : DISC_IMAGE_SECTOR_SIZE] = 0;
    booted(text, boot, sizeof(boot));
    if (boot[0] == 0) {
        return "That is not a PlayStation 2 game's disc.";
    }
    if (strcmp(boot, OUR_BOOT) != 0) {
        snprintf(why, sizeof(why), "That is another disc (%s). This needs the North American Eternal Ring, SLUS-20015.",
                 boot);
        return why;
    }
    if (cnf.end == 0 || disc_image_read(image, cnf.end - 1, 1, text) != 1) {
        return "That disc image is cut short: its end is missing. Copy it or make it again.";
    }
    return NULL;
}

const char *port_disc_check(const char *path) {
    static char why[256];
    DiscImage *image = NULL;
    DiscImageResult result;
    const char *answer;
    FILE *file = fopen(path, "rb");

    if (file == NULL) {
        return "That file cannot be opened.";
    }
    result = disc_image_open(file, &image);
    if (result != DISC_IMAGE_OK) {
        snprintf(why, sizeof(why), "That file cannot be used: %s.", disc_image_result_text(result));
        return why;
    }
    answer = check_image(image);
    disc_image_close(image);
    return answer;
}
