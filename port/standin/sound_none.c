/* STAND-IN until port/audio exists: the sound modules' interface (port/include/port/sound_iop.h) with no sound. Every
   command is taken, transfers are done at once, no sequence or stream ever plays. CMake leaves this file out when
   port/audio is there. */
#include <string.h>

#include "port/iop.h"
#include "port/sound_iop.h"

/* where the driver's own buffers would be: below the IOP heap (port/sdk/sif.c) */
#define COMMAND_BUFFER 0x000F0000u
#define UPLOAD_BUFFER 0x000F4000u

static uint32_t word(const void *send, int ssize, int index) {
    uint32_t value = 0;

    if (ssize >= (index + 1) * 4) {
        memcpy(&value, (const uint8_t *)send + index * 4, 4);
    }
    return value;
}

static void driver(uint32_t command, const void *send, int ssize, void *recv, int rsize) {
    uint32_t result = 0;

    switch (command) {
    case 0x10:
        result = COMMAND_BUFFER;
        break;
    case 0x80: /* the transfer is done */
        result = 1;
        break;
    case 0x90: /* bytes taken */
        result = word(send, ssize, 5);
        break;
    case 0xA0:
        result = UPLOAD_BUFFER;
        break;
    default:
        break;
    }
    if (recv != NULL && rsize >= 4) {
        memcpy(recv, &result, 4);
    }
}

void port_sound_sample(float gain) {
    (void)gain;
}

int port_sound_cue(int which, const void *list, int size) {
    (void)which;
    (void)list;
    (void)size;
    return 1;
}

void port_sound_hold(int on) {
    (void)on;
}

void port_sound_init(int device) {
    (void)device;
    port_iop_register(SOUND_IOP_SERVICE, driver);
}

void port_sound_vblank(void) {
}

int port_sd_remote(int command, const int32_t args[6]) {
    (void)command;
    (void)args;
    return 0;
}

void (*port_sound_describe)(void (*line)(const char *text));
