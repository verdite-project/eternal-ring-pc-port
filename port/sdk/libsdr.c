/* libsdr (sdk/libsdr.h) for the PC port: Sony's remote calls to libsd on the IOP, handed to the sound side
   (port/include/port/sound_iop.h). Each command's words are read as its callers give them: the library itself always
   copies six, whatever was passed. */
#include <stdarg.h>
#include <stdint.h>

#include "port/sound_iop.h"

/* (sdk/libsdr.h is not included: it declares the EE library's own variables) */
int sceSdRemoteInit(void);
int sceSdRemote(int mode, ...);

int sceSdRemoteInit(void) {
    return 0;
}

int sceSdRemote(int mode, ...) {
    int32_t args[6] = {0};
    int count = 0;
    int command;
    va_list list;

    (void)mode; /* 1: wait for the answer; every call is done when it returns */
    va_start(list, mode);
    command = va_arg(list, int);
    switch (command) {
    case 0x8010: /* sceSdSetParam: entry, value */
    case 0x8100: /* sceSdBlockTransStatus: core, flag */
        count = 2;
        break;
    case 0x80E0: /* sceSdBlockTrans: core, mode, address, bytes */
        count = 4;
        break;
    default:
        break;
    }
    for (int i = 0; i < count; i++) {
        args[i] = va_arg(list, int);
    }
    va_end(list);
    return port_sd_remote(command, args);
}
