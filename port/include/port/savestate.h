/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* Save states (docs/SAVE_STATES.md): the whole running game written to a file, and read back. F5 saves, F7 loads. A
   request is taken at the next vblank, where every thread of the game is in a kernel call; never in the middle of the
   game's code. A state loads only in the program that made it, with the same disc and renderer: a quick save
   (port/include/port/quicksave.h) is the one that lasts.

   Every request ends in a notice, "State saved" once the file is written. */
#ifndef PORT_SAVESTATE_H
#define PORT_SAVESTATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Slot 0 is the keys' and the menu's; the command line has 0 to 99. */
#define PORT_STATE_SLOTS 100
void port_state_request_save(int slot);
void port_state_request_load(int slot);
/* NULL when the slot has a state that this run can load, and when it was made (seconds since 1970); else why not, as
   "it was made by another version of the port" */
const char *port_state_check(int slot, int64_t *time);

/* ---- The port's side --------------------------------------------------------------------------------------------- */

/* --state-save-at V[:SLOT],... and --state-load [V:]SLOT: 0 when one is not understood. A load without a vblank is done
   before the game starts, and ends the program when it fails. */
int port_state_options(const char *save_at, const char *load);
/* (the kernel, at the end of each vblank) 1 when there is something to do: the thread that runs then switches to the
   host's fiber, for port_state_host. After a load the kernel goes on with the state's own thread. */
int port_state_wanted(void);
void port_state_host(void);

/* Each part of the PC's PS2 writes its state into a state, or reads it back, through one function that does both:
   port_state_bytes copies `size` bytes at `data` into the state when saving, and from it when loading. A part lists
   its variables in the same order either way. */
typedef struct PortStateIo PortStateIo;
struct PortStateIo {
    void (*bytes)(PortStateIo *io, void *data, size_t size);
    int loading;
};

static inline void port_state_bytes(PortStateIo *io, void *data, size_t size) {
    io->bytes(io, data, size);
}
#define PORT_STATE(io, variable) port_state_bytes((io), &(variable), sizeof(variable))

/* The parts, in the order a state holds them; each on the game's thread. */
void port_memory_state(PortStateIo *io);  /* game RAM, the scratchpad, VU0, the register pages */
void port_fiber_state(PortStateIo *io);   /* the EE threads' fibers and their stacks */
void port_kernel_state(PortStateIo *io);  /* threads, semaphores, handlers, timers, EE time */
void port_dmac_state(PortStateIo *io);
void port_vif1_state(PortStateIo *io);
void port_vu1_state(PortStateIo *io);
void port_gs_state(PortStateIo *io);      /* the renderer's GS: its memory, registers, a transfer under way */
void port_pad_state(PortStateIo *io);     /* the pad, and port_play_state */
void port_play_state(PortStateIo *io);    /* the play actions (play_input.c) */
void port_cdvd_state(PortStateIo *io);
void port_sif_state(PortStateIo *io);     /* the IOP's memory and heap */
void port_sifdev_state(PortStateIo *io);  /* the files the game has open on the disc */
void port_libc_state(PortStateIo *io);
void port_mc_state(PortStateIo *io);      /* the memory card's calls (no file may be open) */
void port_sound_state(PortStateIo *io);   /* the sound driver, the effects, the music and its stream */
void port_quick_state(PortStateIo *io);   /* a quick load under way (quicksave.c) */
void port_native_state(PortStateIo *io);  /* (port_gs_state's) the native renderer's texture memory and kept frame */

/* Why a state cannot be taken now (NULL: it can). */
const char *port_mc_state_busy(void);
/* Why there can be none in this run */
const char *port_gs_state_refused(void);
/* The renderers whose state it is: "soft", "native", "native+soft" */
void port_gs_state_name(char *out, size_t size);

/* 1 when game RAM (memory.c) and the EE threads' stacks (fiber.c) are at their fixed addresses, which save states
   need */
int port_memory_fixed(void);
int port_fiber_fixed(void);

#ifdef __cplusplus
}
#endif

#endif
