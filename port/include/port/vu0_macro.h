/* The game's VU0 macro-mode inline asm (decomp include/game/math.h and three game files) as C. The
   patches turn each asm instruction into the operation of the same name here, in the same order, on
   VU0's registers in ee_vu0 (port/host.h): the game loads matrices into vf1..vf13 with one call and
   uses them in later ones, so the registers keep their values between calls, as on the PS2. The
   nops, which only waited for the pipeline, are gone.

   The arithmetic is the VU's, not IEEE 754's (port/vu_float.h): models are drawn partly by the EE
   with VU0 and partly by VU1 programs, and what must cover the same pixels has to round the same way.
   The VU's MADD rounds the product and then the sum. */
#ifndef PORT_VU0_MACRO_H
#define PORT_VU0_MACRO_H

#include <stdint.h>

#include "port/host.h"
#include "port/vu_float.h"

/* The lanes an instruction writes: .xyzw is all four */
#define VU0_XYZW 0xF
#define VU0_XYZ 0x7
#define VU0_Z 0x4
#define VU0_W 0x8
/* The accumulator as a destination */
#define VU0_ACC (-1)

static inline float *vu0_reg(int reg) {
    return reg == VU0_ACC ? ee_vu0.acc : ee_vu0.vf[reg];
}

/* the "bc" field: one lane of ft given to every lane (vmulx, vmaddw, ...) */
static inline float vu0_lane(int reg, int lane) {
    return ee_vu0.vf[reg][lane];
}

static inline void vu0_lqc2(int reg, const void *src, int offset) {
    __builtin_memcpy(ee_vu0.vf[reg], (const unsigned char *)src + offset, 16);
}

static inline void vu0_sqc2(int reg, void *dst, int offset) {
    __builtin_memcpy((unsigned char *)dst + offset, ee_vu0.vf[reg], 16);
}

/* qmtc2 of a float in a general register: the game only uses its x lane */
static inline void vu0_qmtc2_f(int reg, float x) {
    ee_vu0.vf[reg][0] = x;
}

#define VU0_EACH_LANE(mask, i) for (i = 0; i < 4; i++) if (((mask) >> i) & 1)

static inline void vu0_mul(int mask, int fd, int fs, int ft) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FMul(ee_vu0.vf[fs][i], ee_vu0.vf[ft][i]);
}

static inline void vu0_mul_f(int mask, int fd, int fs, float t) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FMul(ee_vu0.vf[fs][i], t);
}

static inline void vu0_madd_f(int mask, int fd, int fs, float t) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FAdd(ee_vu0.acc[i], Vu_FMul(ee_vu0.vf[fs][i], t));
}

static inline void vu0_add(int mask, int fd, int fs, int ft) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FAdd(ee_vu0.vf[fs][i], ee_vu0.vf[ft][i]);
}

static inline void vu0_add_f(int mask, int fd, int fs, float t) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FAdd(ee_vu0.vf[fs][i], t);
}

static inline void vu0_sub(int mask, int fd, int fs, int ft) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FSub(ee_vu0.vf[fs][i], ee_vu0.vf[ft][i]);
}

static inline void vu0_max_f(int mask, int fd, int fs, float t) {
    int i;

    VU0_EACH_LANE(mask, i) vu0_reg(fd)[i] = Vu_FMax(ee_vu0.vf[fs][i], t);
}

/* vopmula/vopmsub: the two halves of a cross product */
static inline void vu0_opmula(int fs, int ft) {
    const float *s = ee_vu0.vf[fs], *t = ee_vu0.vf[ft];

    ee_vu0.acc[0] = Vu_FMul(s[1], t[2]);
    ee_vu0.acc[1] = Vu_FMul(s[2], t[0]);
    ee_vu0.acc[2] = Vu_FMul(s[0], t[1]);
}

static inline void vu0_opmsub(int fd, int fs, int ft) {
    const float *s = ee_vu0.vf[fs], *t = ee_vu0.vf[ft];
    float x = Vu_FSub(ee_vu0.acc[0], Vu_FMul(s[1], t[2]));
    float y = Vu_FSub(ee_vu0.acc[1], Vu_FMul(s[2], t[0]));
    float z = Vu_FSub(ee_vu0.acc[2], Vu_FMul(s[0], t[1]));

    ee_vu0.vf[fd][0] = x;
    ee_vu0.vf[fd][1] = y;
    ee_vu0.vf[fd][2] = z;
}

/* The divider: the result goes to Q */
static inline void vu0_div_q(int fs, int fs_lane, int ft, int ft_lane) {
    ee_vu0.q = Vu_FDiv(ee_vu0.vf[fs][fs_lane], ee_vu0.vf[ft][ft_lane]);
}

static inline void vu0_sqrt_q(int ft, int ft_lane) {
    ee_vu0.q = Vu_FSqrt(ee_vu0.vf[ft][ft_lane]);
}

static inline void vu0_rsqrt_q(int fs, int fs_lane, int ft, int ft_lane) {
    ee_vu0.q = Vu_FRsqrt(ee_vu0.vf[fs][fs_lane], ee_vu0.vf[ft][ft_lane]);
}

/* vftoiN/vitofN on all lanes; shift = N, the fixed point's fraction bits */
static inline void vu0_ftoi(int ft, int fs, int shift) {
    int32_t out[4];
    int i;

    for (i = 0; i < 4; i++) {
        out[i] = vu_float_ftoi(vu_float_bits(ee_vu0.vf[fs][i]), shift);
    }
    __builtin_memcpy(ee_vu0.vf[ft], out, 16);
}

static inline void vu0_itof(int ft, int fs, int shift) {
    int32_t in[4];
    int i;

    __builtin_memcpy(in, ee_vu0.vf[fs], 16);
    for (i = 0; i < 4; i++) {
        ee_vu0.vf[ft][i] = vu_float_from_bits(vu_float_itof(in[i], shift));
    }
}

#endif
