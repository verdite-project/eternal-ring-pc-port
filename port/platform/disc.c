/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The game's disc (port/include/port/platform.h): the user's disc image (an .iso or a .chd), listed once
   at start-up, and read by sector for libcdvd (port/sdk/libcdvd.c). One reader: the game's thread. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/disc_image.h"
#include "port/host.h"
#include "port/iso9660.h"
#include "port/platform.h"

typedef struct {
    char path[128]; /* "\IOP\PADMAN.IRX": the disc's, upper case, no version */
    uint32_t lsn;
    uint32_t size;
} DiscFile;

/* How long a read that fails is tried again: a sleeping disk, a network folder or a USB disk just after the PC woke up */
#define READ_AGAIN_SECONDS 15.0

static DiscImage *image;
static char *image_path;
static uint32_t disc_sectors;
static DiscFile *files;
static size_t file_count;
static size_t file_capacity;

static void add_file(void *context, const char *path, uint32_t lsn, uint32_t size) {
    DiscFile *file;
    size_t i;

    (void)context;
    if (file_count == file_capacity) {
        size_t capacity = file_capacity ? file_capacity * 2 : 256;
        DiscFile *grown = realloc(files, capacity * sizeof(DiscFile));

        if (grown == NULL) {
            PORT_FATAL("out of memory listing the disc");
        }
        files = grown;
        file_capacity = capacity;
    }
    file = &files[file_count++];
    for (i = 0; path[i] != 0 && i < sizeof(file->path) - 1; i++) {
        file->path[i] = (char)toupper((unsigned char)path[i]);
    }
    file->path[i] = 0;
    file->lsn = lsn;
    file->size = size;
}

void port_disc_open(const char *path) {
    FILE *file;
    DiscImageResult result;
    Iso9660Result listed;

    if (path == NULL) {
        PORT_FATAL("no disc: give the disc image with --disc PATH (an .iso or a .chd of your own disc)");
    }
    file = fopen(path, "rb");
    if (file == NULL) {
        PORT_FATAL("cannot open the disc image %s", path);
    }
    result = disc_image_open(file, &image);
    if (result != DISC_IMAGE_OK) {
        PORT_FATAL("%s: %s", path, disc_image_result_text(result));
    }
    listed = iso9660_list(image, &disc_sectors, add_file, NULL);
    if (listed != ISO9660_OK) {
        PORT_FATAL("%s: not a readable ISO 9660 disc", path);
    }
    image_path = strdup(path);
    port_log("disc: %s (%s), %zu files, %u sectors", path, disc_image_format(image), file_count, disc_sectors);
}

/* The disc's form of a path the game names: "cdrom0:\IOP\PADMAN.IRX;1" -> "\IOP\PADMAN.IRX". */
static void disc_path(const char *name, char *out, size_t out_size) {
    const char *colon = strchr(name, ':');
    size_t n = 0;

    if (colon != NULL) {
        name = colon + 1;
    }
    if (*name != '\\' && *name != '/' && n + 1 < out_size) {
        out[n++] = '\\';
    }
    for (; *name != 0 && *name != ';' && n + 1 < out_size; name++) {
        out[n++] = *name == '/' ? '\\' : (char)toupper((unsigned char)*name);
    }
    out[n] = 0;
}

int port_disc_find(const char *name, uint32_t *lsn, uint32_t *size) {
    char path[128];
    size_t i;

    disc_path(name, path, sizeof(path));
    for (i = 0; i < file_count; i++) {
        if (strcmp(files[i].path, path) == 0) {
            *lsn = files[i].lsn;
            *size = files[i].size;
            return 1;
        }
    }
    return 0;
}

/* The image opened anew for each try: a file whose disk went away for a moment does not come back by itself */
static int read_again(uint32_t lsn, uint32_t sectors, void *buffer) {
    double waited = 0.0, pause = 0.05;

    port_log("disc: cannot read sectors %u..%u: trying again", lsn, lsn + sectors - 1);
    while (image_path != NULL && waited < READ_AGAIN_SECONDS) {
        DiscImage *again;
        FILE *file;

        port_sleep(pause);
        waited += pause;
        pause = pause < 0.5 ? pause * 2.0 : 1.0;
        file = fopen(image_path, "rb");
        if (file == NULL || disc_image_open(file, &again) != DISC_IMAGE_OK) {
            continue;
        }
        disc_image_close(image);
        image = again;
        if (disc_image_read(image, lsn, sectors, buffer) == sectors) {
            port_log("disc: read after %.2f seconds", waited);
            return 1;
        }
    }
    return 0;
}

int port_disc_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    if (image == NULL || lsn > disc_sectors || sectors > disc_sectors - lsn) {
        return 0;
    }
    return disc_image_read(image, lsn, sectors, buffer) == sectors || read_again(lsn, sectors, buffer);
}
