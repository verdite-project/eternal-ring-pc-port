/* The EE's file calls (sdk/sifdev.h) for the PC port: files on the player's disc, read only ("cdrom0:\\...;1"). The
   development host's files (host0:) do not exist. The game's thread only. */
#include <string.h>

#include "port/host.h"
#include "port/platform.h"
#include "port/savestate.h"
#include "sdk/sifdev.h"

#define SECTOR_BYTES 2048u
#define MAX_FILES 8

static struct {
    int open;
    uint32_t lsn, size, at;
} files[MAX_FILES];

int sceOpen(unsigned char *name, int flags, ...) {
    uint32_t lsn, size;

    (void)flags;
    if (strncmp((const char *)name, "cdrom", 5) != 0 || !port_disc_find((const char *)name, &lsn, &size)) {
        port_log("sceOpen: no file %s", (const char *)name);
        return -1;
    }
    for (int fd = 0; fd < MAX_FILES; fd++) {
        if (!files[fd].open) {
            files[fd].open = 1;
            files[fd].lsn = lsn;
            files[fd].size = size;
            files[fd].at = 0;
            return fd;
        }
    }
    port_log("sceOpen: too many files open for %s", (const char *)name);
    return -1;
}

static int is_open(unsigned int fd) {
    return fd < MAX_FILES && files[fd].open;
}

int sceClose(unsigned int fd) {
    if (!is_open(fd)) {
        return -1;
    }
    files[fd].open = 0;
    return 0;
}

/* whence: 0 from the start, 1 from here, 2 from the end */
int sceLseek(unsigned int fd, int offset, int whence) {
    int64_t at;

    if (!is_open(fd) || whence < 0 || whence > 2) {
        return -1;
    }
    at = (int64_t)offset + (whence == 1 ? files[fd].at : whence == 2 ? files[fd].size : 0);
    if (at < 0 || at > files[fd].size) {
        return -1;
    }
    files[fd].at = (uint32_t)at;
    return (int)at;
}

int sceRead(int fd, void *buf, int nbyte) {
    static uint8_t sector[SECTOR_BYTES];
    uint32_t left, done = 0;

    if (!is_open((unsigned int)fd) || nbyte < 0) {
        return -1;
    }
    left = files[fd].size - files[fd].at;
    left = (uint32_t)nbyte < left ? (uint32_t)nbyte : left;
    while (done < left) {
        uint32_t skip = files[fd].at % SECTOR_BYTES;
        uint32_t piece = SECTOR_BYTES - skip < left - done ? SECTOR_BYTES - skip : left - done;

        if (!port_disc_read(files[fd].lsn + files[fd].at / SECTOR_BYTES, 1, sector)) {
            return -1;
        }
        memcpy((uint8_t *)buf + done, sector + skip, piece);
        files[fd].at += piece;
        done += piece;
    }
    return (int)done;
}

int sceWrite(int fd, void *buf, int nbyte) {
    (void)fd;
    (void)buf;
    (void)nbyte;
    return -1;
}

/* (a save state) */
void port_sifdev_state(PortStateIo *io) {
    PORT_STATE(io, files);
}
