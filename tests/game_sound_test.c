/* The game's own side of the sound (src/game/sound/sound.c) with a driver made up here: what it sets up must be where it
   says, and an effect that is played must get to the driver. It is the whole game, linked with this file's main in the
   place of the program's: no disc. */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "game/sound.h"
#include "sdk/sifrpc.h"
#include "port/iop.h"
#include "port/platform.h"
#include "port/sound_iop.h"

#define COMMAND_BUFFER 0xF0000

static int failures;
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                                   \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

PortOptions port_options = {.headless = 1, .no_audio = 1};
void port_log(const char *format, ...) {
    (void)format;
}
const char *port_data_dir(void) {
    return ".";
}

/* ---- The driver ------------------------------------------------------------------------------------- */
static int lists; /* of effects it was told to read */
static uint8_t list[64];

static void driver(uint32_t command, const void *send, int send_size, void *receive, int receive_size) {
    int32_t answer = command == 0x10 ? COMMAND_BUFFER : 0;

    (void)send;
    (void)send_size;
    if (command == 0x1080) {
        lists++;
        memcpy(list, port_iop_ram() + COMMAND_BUFFER, sizeof(list));
    }
    if (receive != NULL && receive_size >= 4) {
        memcpy(receive, &answer, 4);
    }
}

int main(void) {
    int32_t length;

    port_memory_init();
    port_address_init();
    port_iop_register(SOUND_IOP_SERVICE, driver);
    sceSifInitRpc(0);
    CHECK(SoundDriver_Init() == 0);
    SoundDriver_EnableOutput();
    CHECK(SoundDriver_FlushCommands() == 0);
    CHECK(lists == 1);

    /* an effect: its bytes are where the driver reads them, not at the address 0 */
    memset(port_iop_ram(), 0, 64);
    CHECK(SoundDriver_ProgramChange(0, 0x40 + 3, 21) == 0);
    CHECK(SoundDriver_FlushCommands() == 0);
    CHECK(lists == 2);
    memcpy(&length, list, 4);
    CHECK(length == 5);
    CHECK(list[4] == 0xFF && list[6] == 2 && list[7] == 3 && list[8] == 21);
    memcpy(&length, port_iop_ram(), 4);
    CHECK(length == 0);
    /* and the list starts anew */
    CHECK(SoundDriver_FlushCommands() == 0);
    memcpy(&length, list, 4);
    CHECK(length == 0);
    if (failures == 0) {
        puts("game_sound_test: ok");
    }
    return failures != 0;
}
