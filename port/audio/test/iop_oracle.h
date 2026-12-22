/* The disc's own sound modules, run here: FSIOPSND.IRX, MODMIDI.IRX and MODHSYN.IRX, read from the player's disc and
   interpreted (a MIPS R3000, and the few IOP kernel calls they make), over the port's libsd (sd.h). It answers the same
   calls as port/audio's C, so a test can give both the same calls and compare every libsd call they make, with the
   frame it is made at, and the sound that comes out.
   LIBSD.IRX itself can be run too, against a register file, to compare the port's libsd with it. Tests only. */
#ifndef PORT_AUDIO_IOP_ORACLE_H
#define PORT_AUDIO_IOP_ORACLE_H

#include <stdint.h>

#include "sound_rig.h"

/* rig_start(&iop_oracle) runs the scenario that follows on the disc's modules */
extern const RigTarget iop_oracle;
/* What it could not do (an unknown instruction or kernel call): 0 when all is well */
extern int iop_oracle_errors;
extern uint64_t iop_oracle_instructions;
/* The sectors half of a stream's ring holds; 0: not known. At the end of a stream the driver may read a sector more than
   a half holds: on the PS2 it lands on the start of the other half after that was played, here before, as a read takes
   no time. With this it is left out. */
extern uint32_t iop_oracle_half_ring;

/* LIBSD.IRX: loads it and runs its entry; then its exports by number. `oracle_registers` is the SPU2's register file as
   the module left it, 0x1F900000 on, by halfword. */
int iop_oracle_libsd_start(const SoundHost *host);
uint32_t iop_oracle_libsd(int export_number, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3);
extern uint16_t oracle_registers[0x400];

#endif
