/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* Save states: the parts of the PC's PS2 each write their state out, or read it back, through the functions below. The
   part that makes a file of them (Citadel's port/platform/savestate.c) has not come over yet; nothing calls these
   until then. */
#ifndef PORT_SAVESTATE_H
#define PORT_SAVESTATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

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
void port_pad_state(PortStateIo *io);
void port_cdvd_state(PortStateIo *io);
void port_sif_state(PortStateIo *io);     /* the IOP's memory and heap */
void port_libc_state(PortStateIo *io);
void port_mc_state(PortStateIo *io);      /* the memory card's calls (no file may be open) */
void port_sound_state(PortStateIo *io);   /* the sound driver, the effects, the music and its stream */

/* Why a state cannot be taken now (NULL: it can). */
const char *port_mc_state_busy(void);

/* 1 when game RAM (memory.c) and the EE threads' stacks (fiber.c) are at their fixed addresses, which save states
   need */
int port_memory_fixed(void);
int port_fiber_fixed(void);

#ifdef __cplusplus
}
#endif

#endif
