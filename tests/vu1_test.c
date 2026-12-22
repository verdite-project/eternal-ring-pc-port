/* VU1 and VIF1 (port/platform/vu1.c, vif1.c) one instruction and one VIF code at a time: small programs assembled here,
   uploaded and started through VIF1 as the game does it, with results worked out by hand from the VU User's Manual.
   Everything the game's four programs use is here (tests/vu1_disc_test.c takes the census), and most of the rest. */
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "port/host.h"
#include "port/platform.h"

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* ---- What vu1.c and vif1.c use of the port ---- */
static uint8_t vu_memory[0x10000] __attribute__((aligned(16)));
static uint8_t sent[4096]; /* the last thing given to the GS */
static size_t sent_bytes;
static int sent_path, sent_count;
static jmp_buf stopped;
static char stop_text[256];

void *ee_hw_ptr(uint32_t ee_address) {
    return vu_memory + (ee_address & 0xFFFF);
}

void port_gs_gif(int path, const void *data, size_t bytes) {
    if (path != sent_path) {
        sent_bytes = 0;
    }
    sent_path = path;
    sent_count++;
    if (sent_bytes + bytes <= sizeof(sent)) {
        memcpy(sent + sent_bytes, data, bytes);
    }
    sent_bytes += bytes;
}

void port_fatal(const char *file, int line, const char *format, ...) {
    va_list args;

    (void)file;
    (void)line;
    va_start(args, format);
    vsnprintf(stop_text, sizeof(stop_text), format, args);
    va_end(args);
    longjmp(stopped, 1);
}

void port_todo(const char *what, const char *file, int line) {
    fprintf(stderr, "%s:%d: %s\n", file, line, what);
    failures++;
}

/* ---- An assembler ---- */
enum { X = 8, Y = 4, Z = 2, W = 1, XYZ = 14, XYZW = 15 };
enum { BX, BY, BZ, BW }; /* the broadcast field, and DIV's fsf and ftf */

/* upper: op 0x00-0x2F, or special 0x00-0x2F */
static uint32_t up(uint32_t op, uint32_t dest, uint32_t fd, uint32_t fs, uint32_t ft) {
    return dest << 21 | ft << 16 | fs << 11 | fd << 6 | op;
}
static uint32_t up_special(uint32_t op, uint32_t dest, uint32_t fs, uint32_t ft) {
    return dest << 21 | ft << 16 | fs << 11 | (op >> 2) << 6 | 0x3C | (op & 3);
}
#define NOP up_special(0x2F, 0, 0, 0)
#define E_BIT 0x40000000u
#define I_BIT 0x80000000u
#define ADDbc(bc, dest, fd, fs, ft) up(0x00 + (bc), dest, fd, fs, ft)
#define SUBbc(bc, dest, fd, fs, ft) up(0x04 + (bc), dest, fd, fs, ft)
#define MADDbc(bc, dest, fd, fs, ft) up(0x08 + (bc), dest, fd, fs, ft)
#define MSUBbc(bc, dest, fd, fs, ft) up(0x0C + (bc), dest, fd, fs, ft)
#define MAXbc(bc, dest, fd, fs, ft) up(0x10 + (bc), dest, fd, fs, ft)
#define MINIbc(bc, dest, fd, fs, ft) up(0x14 + (bc), dest, fd, fs, ft)
#define MULbc(bc, dest, fd, fs, ft) up(0x18 + (bc), dest, fd, fs, ft)
#define MULq(dest, fd, fs) up(0x1C, dest, fd, fs, 0)
#define MAXi(dest, fd, fs) up(0x1D, dest, fd, fs, 0)
#define MULi(dest, fd, fs) up(0x1E, dest, fd, fs, 0)
#define MINIi(dest, fd, fs) up(0x1F, dest, fd, fs, 0)
#define ADDq(dest, fd, fs) up(0x20, dest, fd, fs, 0)
#define MADDq(dest, fd, fs) up(0x21, dest, fd, fs, 0)
#define ADDi(dest, fd, fs) up(0x22, dest, fd, fs, 0)
#define SUBi(dest, fd, fs) up(0x26, dest, fd, fs, 0)
#define ADD(dest, fd, fs, ft) up(0x28, dest, fd, fs, ft)
#define MADD(dest, fd, fs, ft) up(0x29, dest, fd, fs, ft)
#define MUL(dest, fd, fs, ft) up(0x2A, dest, fd, fs, ft)
#define MAX(dest, fd, fs, ft) up(0x2B, dest, fd, fs, ft)
#define SUB(dest, fd, fs, ft) up(0x2C, dest, fd, fs, ft)
#define MSUB(dest, fd, fs, ft) up(0x2D, dest, fd, fs, ft)
#define OPMSUB(fd, fs, ft) up(0x2E, XYZ, fd, fs, ft)
#define MINI(dest, fd, fs, ft) up(0x2F, dest, fd, fs, ft)
#define ADDAbc(bc, dest, fs, ft) up_special(0x00 + (bc), dest, fs, ft)
#define MADDAbc(bc, dest, fs, ft) up_special(0x08 + (bc), dest, fs, ft)
#define ITOF0(dest, ft, fs) up_special(0x10, dest, fs, ft)
#define ITOF4(dest, ft, fs) up_special(0x11, dest, fs, ft)
#define ITOF12(dest, ft, fs) up_special(0x12, dest, fs, ft)
#define ITOF15(dest, ft, fs) up_special(0x13, dest, fs, ft)
#define FTOI0(dest, ft, fs) up_special(0x14, dest, fs, ft)
#define FTOI4(dest, ft, fs) up_special(0x15, dest, fs, ft)
#define MULAbc(bc, dest, fs, ft) up_special(0x18 + (bc), dest, fs, ft)
#define MULAq(dest, fs) up_special(0x1C, dest, fs, 0)
#define ABS(dest, ft, fs) up_special(0x1D, dest, fs, ft)
#define CLIPw(fs, ft) up_special(0x1F, XYZ, fs, ft)
#define ADDA(dest, fs, ft) up_special(0x28, dest, fs, ft)
#define MULA(dest, fs, ft) up_special(0x2A, dest, fs, ft)
#define OPMULA(fs, ft) up_special(0x2E, XYZ, fs, ft)

/* lower */
static uint32_t low(uint32_t op, uint32_t dest, uint32_t it, uint32_t is, uint32_t id) {
    return 0x80000000u | dest << 21 | it << 16 | is << 11 | id << 6 | op;
}
static uint32_t low_special(uint32_t op, uint32_t dest, uint32_t it, uint32_t is) {
    return 0x80000000u | dest << 21 | it << 16 | is << 11 | (op >> 2) << 6 | 0x3C | (op & 3);
}
static uint32_t low_imm(uint32_t top, uint32_t dest, uint32_t it, uint32_t is, int32_t imm11) {
    return top << 25 | dest << 21 | it << 16 | is << 11 | ((uint32_t)imm11 & 0x7FF);
}
#define LNOP low_special(0x30, 0, 0, 0) /* MOVE of no field */
#define LQ(dest, ft, imm, is) low_imm(0x00, dest, ft, is, imm)
#define SQ(dest, fs, imm, it) low_imm(0x01, dest, it, fs, imm)
#define ILW(dest, it, imm, is) low_imm(0x04, dest, it, is, imm)
#define ISW(dest, it, imm, is) low_imm(0x05, dest, it, is, imm)
#define IADDIU(it, is, imm) (0x08u << 25 | ((uint32_t)(imm) & 0x7800) << 10 | (it) << 16 | (is) << 11 | ((imm) & 0x7FF))
#define ISUBIU(it, is, imm) (0x09u << 25 | ((uint32_t)(imm) & 0x7800) << 10 | (it) << 16 | (is) << 11 | ((imm) & 0x7FF))
#define FCEQ(imm) (0x10u << 25 | (imm))
#define FCSET(imm) (0x11u << 25 | (imm))
#define FCAND(imm) (0x12u << 25 | (imm))
#define FCOR(imm) (0x13u << 25 | (imm))
#define FMAND(it, is) low_imm(0x1A, 0, it, is, 0)
#define FCGET(it) low_imm(0x1C, 0, it, 0, 0)
#define BRANCH(imm) low_imm(0x20, 0, 0, 0, imm)
#define BAL(it, imm) low_imm(0x21, 0, it, 0, imm)
#define JR(is) low_imm(0x24, 0, 0, is, 0)
#define IBEQ(it, is, imm) low_imm(0x28, 0, it, is, imm)
#define IBNE(it, is, imm) low_imm(0x29, 0, it, is, imm)
#define IBLTZ(is, imm) low_imm(0x2C, 0, 0, is, imm)
#define IBGEZ(is, imm) low_imm(0x2F, 0, 0, is, imm)
#define IADD(id, is, it) low(0x30, 0, it, is, id)
#define ISUB(id, is, it) low(0x31, 0, it, is, id)
#define IADDI(it, is, imm5) low(0x32, 0, it, is, (uint32_t)(imm5) & 31)
#define IAND(id, is, it) low(0x34, 0, it, is, id)
#define IOR(id, is, it) low(0x35, 0, it, is, id)
#define MOVE(dest, ft, fs) low_special(0x30, dest, ft, fs)
#define MR32(dest, ft, fs) low_special(0x31, dest, ft, fs)
#define LQI(dest, ft, is) low_special(0x34, dest, ft, is)
#define SQI(dest, fs, it) low_special(0x35, dest, it, fs)
#define LQD(dest, ft, is) low_special(0x36, dest, ft, is)
#define SQD(dest, fs, it) low_special(0x37, dest, it, fs)
#define DIV(fs, fsf, ft, ftf) low_special(0x38, (ftf) << 2 | (fsf), ft, fs)
#define SQRT(ft, ftf) low_special(0x39, (ftf) << 2, ft, 0)
#define RSQRT(fs, fsf, ft, ftf) low_special(0x3A, (ftf) << 2 | (fsf), ft, fs)
#define WAITQ low_special(0x3B, 0, 0, 0)
#define MTIR(it, fs, fsf) low_special(0x3C, fsf, it, fs)
#define MFIR(dest, ft, is) low_special(0x3D, dest, ft, is)
#define ILWR(dest, it, is) low_special(0x3E, dest, it, is)
#define ISWR(dest, it, is) low_special(0x3F, dest, it, is)
#define MFP(dest, ft) low_special(0x64, dest, ft, 0)
#define XTOP(it) low_special(0x68, 0, it, 0)
#define XITOP(it) low_special(0x69, 0, it, 0)
#define XGKICK(is) low_special(0x6C, 0, 0, is)
#define ESADD(fs) low_special(0x70, XYZ, 0, fs)
#define ELENG(fs) low_special(0x72, XYZ, 0, fs)
#define ERLENG(fs) low_special(0x73, XYZ, 0, fs)
#define ESUM(fs) low_special(0x76, XYZW, 0, fs)
#define ERCPR(fs, fsf) low_special(0x7A, fsf, 0, fs)
#define WAITP low_special(0x7B, 0, 0, 0)

/* ---- VIF codes ---- */
#define VIF(cmd, num, imm) ((uint32_t)(cmd) << 24 | (uint32_t)(num) << 16 | (uint32_t)(imm))
#define STCYCL(cl, wl) VIF(0x01, 0, (wl) << 8 | (cl))
#define OFFSET(n) VIF(0x02, 0, n)
#define BASE(n) VIF(0x03, 0, n)
#define ITOP(n) VIF(0x04, 0, n)
#define STMOD(n) VIF(0x05, 0, n)
#define MSCAL(address) VIF(0x14, 0, address)
#define MSCNT VIF(0x17, 0, 0)
#define STMASK VIF(0x20, 0, 0)
#define STROW VIF(0x30, 0, 0)
#define STCOL VIF(0x31, 0, 0)
#define MPG(num, address) VIF(0x4A, (num) & 0xFF, address)
#define DIRECT(qwords) VIF(0x50, 0, qwords)
#define UNPACK(format, num, address) VIF(0x60 | (format), num, address)
enum { S_32 = 0, S_16 = 1, V2_16 = 5, V3_32 = 8, V3_8 = 10, V4_32 = 12, V4_16 = 13, V4_8 = 14, V4_5 = 15, MASKED = 0x10 };
#define UNSIGNED 0x4000
#define AT_TOPS 0x8000

static void vif_code(uint32_t code) {
    port_vif1_feed(&code, 1);
}

/* ---- Programs: pairs collected, uploaded and run ---- */
static uint32_t program[2 * 256];
static uint32_t pairs;

static void pair(uint32_t upper, uint32_t lower) {
    program[pairs * 2] = lower;
    program[pairs * 2 + 1] = upper;
    pairs++;
}

static void nops(int count) {
    while (count-- > 0) {
        pair(NOP, LNOP);
    }
}

static uint32_t bits(float f) {
    uint32_t u;

    memcpy(&u, &f, 4);
    return u;
}

static uint32_t *qword(uint32_t address) {
    return (uint32_t *)(port_vu1_data() + (address & 1023) * 16);
}

static void put(uint32_t address, float x, float y, float z, float w) {
    uint32_t *q = qword(address);

    q[0] = bits(x);
    q[1] = bits(y);
    q[2] = bits(z);
    q[3] = bits(w);
}

static void put_bits(uint32_t address, uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    uint32_t *q = qword(address);

    q[0] = x;
    q[1] = y;
    q[2] = z;
    q[3] = w;
}

static void reset(void) {
    memset(vu_memory, 0, sizeof(vu_memory));
    port_vu1_reset();
    port_vif1_reset();
    sent_bytes = 0;
    sent_path = 0;
    sent_count = 0;
    pairs = 0;
}

static void upload_and_start(uint32_t address) {
    vif_code(MPG(pairs, address));
    port_vif1_feed(program, pairs * 2);
    vif_code(MSCAL(address));
}

/* A test's program: vf01-vf08 loaded from qwords 0-7; the test's own pairs; then vf09-vf24 stored to qwords 32-47 and
   vi01-vi13 to the x of qwords 48-60. */
#define OUT 32u
#define OUT_VI 48u
static void begin(void) {
    uint32_t i;

    pairs = 0;
    for (i = 0; i < 8; i++) {
        pair(NOP, LQ(XYZW, 1 + i, (int32_t)i, 0));
    }
    nops(4);
}

static void run(void) {
    uint32_t i;

    nops(8);
    for (i = 0; i < 16; i++) {
        pair(NOP, SQ(XYZW, 9 + i, (int32_t)(OUT + i), 0));
    }
    for (i = 0; i < 13; i++) {
        pair(NOP, ISW(X, 1 + i, (int32_t)(OUT_VI + i), 0));
    }
    pair(NOP | E_BIT, LNOP);
    pair(NOP, LNOP);
    upload_and_start(0);
}

static int is(uint32_t vf, float x, float y, float z, float w) {
    const uint32_t *q = qword(OUT + vf - 9);

    if (q[0] == bits(x) && q[1] == bits(y) && q[2] == bits(z) && q[3] == bits(w)) {
        return 1;
    }
    fprintf(stderr, "vf%02u is %08X %08X %08X %08X\n", vf, q[0], q[1], q[2], q[3]);
    return 0;
}

static int is_bits(uint32_t vf, uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    const uint32_t *q = qword(OUT + vf - 9);

    if (q[0] == x && q[1] == y && q[2] == z && q[3] == w) {
        return 1;
    }
    fprintf(stderr, "vf%02u is %08X %08X %08X %08X\n", vf, q[0], q[1], q[2], q[3]);
    return 0;
}

static uint32_t vi(uint32_t reg) {
    return *qword(OUT_VI + reg - 1);
}

/* ---- Upper instructions ---- */
static void check_arithmetic(void) {
    reset();
    put(0, 1, 2, 3, 4);
    put(1, 10, 20, 30, 40);
    put(2, 0.5f, -1, 0.25f, -2);
    put(3, 1, 2, 3, 0);
    put(4, 4, 5, 6, 0);
    begin();
    pair(ADD(XYZW, 9, 1, 2), LNOP);
    pair(ADDbc(BX, Y | Z, 10, 1, 2), LNOP);
    pair(SUBbc(BW, XYZW, 11, 1, 2), LNOP);
    pair(MULbc(BZ, XYZW, 12, 1, 3), LNOP);
    pair(MAX(XYZW, 13, 1, 3), LNOP);
    pair(MINI(XYZW, 14, 1, 3), LNOP);
    /* a vector through a matrix, as the transforms do: ACC = vf1 * 0.5; ACC += vf2 * -1; ... */
    pair(MULAbc(BX, XYZW, 1, 3), LNOP);
    pair(MADDAbc(BY, XYZW, 2, 3), LNOP);
    pair(MADDbc(BW, XYZW, 15, 1, 3), LNOP);
    pair(MSUB(XYZW, 16, 1, 3), LNOP);
    /* the cross product vf4 x vf5 */
    pair(OPMULA(4, 5), LNOP);
    pair(OPMSUB(17, 5, 4), LNOP);
    pair(SUB(XYZW, 18, 2, 1), LNOP);
    pair(MUL(X | W, 19, 1, 2), LNOP);
    pair(MINIbc(BX, XYZW, 20, 1, 2), LNOP);
    pair(MAXbc(BY, XYZW, 21, 1, 1), LNOP);
    pair(ABS(XYZW, 22, 3), LNOP);
    pair(MULA(XYZW, 1, 1), LNOP);
    pair(MADD(XYZW, 23, 2, 3), LNOP);
    pair(ADD(XYZW, 0, 1, 1), LNOP); /* vf00 stays 0 0 0 1 */
    nops(4);
    pair(ADDbc(BW, XYZW, 24, 0, 0), LNOP);
    run();
    CHECK(is(9, 11, 22, 33, 44));
    CHECK(is(10, 0, 12, 13, 0));
    CHECK(is(11, -39, -38, -37, -36));
    CHECK(is(12, 0.25f, 0.5f, 0.75f, 1));
    CHECK(is(13, 1, 2, 3, 4));
    CHECK(is(14, 0.5f, -1, 0.25f, -2));
    CHECK(is(15, -11.5f, -23, -34.5f, -46));
    CHECK(is(16, -10, -17, -29.25f, -30));
    CHECK(is(17, -3, 6, -3, 0));
    CHECK(is(18, 9, 18, 27, 36));
    CHECK(is(19, 10, 0, 0, 160));
    CHECK(is(20, 1, 2, 3, 4));
    CHECK(is(21, 2, 2, 3, 4));
    CHECK(is(22, 0.5f, 1, 0.25f, 2));
    CHECK(is(23, 6, -16, 16.5f, -64));
    CHECK(is(24, 1, 1, 1, 2));
}

static void check_floats(void) {
    reset();
    put_bits(0, 0x3F800000, 0x3F8CCCCD, 0x7F000000, 0xFF000000); /* 1, 1.1, 2^127, -2^127 */
    put_bits(1, 0x33FFFFFF, 0x3F8CCCCD, 0x40000000, 0x40800000); /* a little under 2^-23, 1.1, 2, 4 */
    put_bits(2, 0x00800000, 0x80800000, 0x00400000, 0x7FFFFFFF); /* 2^-126, -2^-126, a denormal, the largest */
    put(3, 0.5f, 0.5f, 1, 1);
    begin();
    pair(ADD(X, 9, 1, 2), LNOP);  /* rounds toward zero, not to nearest */
    pair(MUL(Y, 10, 1, 2), LNOP); /* the same */
    pair(MUL(Z | W, 11, 1, 2), LNOP);
    pair(MUL(XYZW, 12, 3, 4), LNOP);
    pair(ADD(W, 13, 3, 3), LNOP);
    pair(MAX(XYZW, 14, 1, 3), LNOP);
    pair(MINI(XYZW, 15, 1, 3), LNOP);
    run();
    CHECK(is_bits(9, 0x3F800000, 0, 0, 0));
    CHECK(is_bits(10, 0, 0x3F9AE148, 0, 0));
    CHECK(is_bits(11, 0, 0, 0x7F800000, 0xFFFFFFFF));          /* 2^128 is a number; -2^129 is too large */
    CHECK(is_bits(12, 0, 0x80000000, 0, 0x7FFFFFFF));          /* too small: zero with its sign; a denormal is zero */
    CHECK(is_bits(13, 0, 0, 0, 0x7FFFFFFF));
    CHECK(is_bits(14, 0x3F800000, 0x3F8CCCCD, 0x7F000000, 0x7FFFFFFF));
    CHECK(is_bits(15, 0x00800000, 0x80800000, 0x00400000, 0xFF000000)); /* compared as they are, not flushed */
}

static void check_conversions(void) {
    reset();
    put_bits(0, 5, (uint32_t)-5, 24, 0x7FFFFFFF);
    put(1, 1.5f, -1.5f, 1e10f, -1e10f);
    put_bits(2, 4096, (uint32_t)-2048, 32768, 1);
    begin();
    pair(ITOF0(XYZW, 9, 1), LNOP);
    pair(ITOF4(XYZW, 10, 1), LNOP);
    pair(FTOI0(XYZW, 11, 2), LNOP);
    pair(FTOI4(XYZW, 12, 2), LNOP);
    pair(ITOF12(XYZW, 13, 3), LNOP);
    pair(ITOF15(XYZW, 14, 3), LNOP);
    run();
    CHECK(is_bits(9, bits(5), bits(-5), bits(24), 0x4EFFFFFF)); /* 2^31 - 1, rounded toward zero */
    CHECK(is_bits(10, bits(0.3125f), bits(-0.3125f), bits(1.5f), 0x4CFFFFFF));
    CHECK(is_bits(11, 1, (uint32_t)-1, 0x7FFFFFFF, 0x80000000));
    CHECK(is_bits(12, 24, (uint32_t)-24, 0x7FFFFFFF, 0x80000000));
    CHECK(is(13, 1, -0.5f, 8, 1.0f / 4096));
    CHECK(is(14, 0.125f, -0.0625f, 1, 1.0f / 32768));
}

static void check_i_register(void) {
    reset();
    put(0, 1, 2, 3, 4);
    begin();
    pair(NOP | I_BIT, bits(2.5f));
    pair(MULi(XYZW, 9, 1) | I_BIT, bits(10)); /* reads the I of before its own pair */
    pair(ADDi(XYZW, 10, 1), LNOP);
    pair(SUBi(XYZW, 11, 1), LNOP);
    pair(MINIi(XYZW, 12, 1) | I_BIT, bits(3));
    pair(MINIi(XYZW, 13, 1), LNOP);
    pair(MAXi(XYZW, 14, 1), LNOP);
    run();
    CHECK(is(9, 2.5f, 5, 7.5f, 10));
    CHECK(is(10, 11, 12, 13, 14));
    CHECK(is(11, -9, -8, -7, -6));
    CHECK(is(12, 1, 2, 3, 4));
    CHECK(is(13, 1, 2, 3, 3));
    CHECK(is(14, 3, 3, 3, 4));
}

/* ---- Q and P ---- */
static void check_divide(void) {
    reset();
    put(0, 1, -1, 0, 4);
    put(1, 0.5f, 0, 9, -9);
    put(2, 8, 16, 1, 3);
    begin();
    pair(NOP, DIV(1, BX, 2, BX));     /* 1 / 0.5, at cycle 0 */
    pair(MULq(XYZW, 9, 1), LNOP);     /* cycle 1: the old Q, 0 */
    nops(4);                          /* 2 to 5 */
    pair(MULq(XYZW, 10, 1), LNOP);    /* 6: still */
    pair(MULq(XYZW, 11, 1), LNOP);    /* 7: the quotient */
    pair(NOP, DIV(1, BW, 2, BX));     /* 4 / 0.5 */
    pair(MULq(XYZW, 12, 1), WAITQ);   /* the pair of WAITQ sees it already */
    pair(NOP, DIV(1, BX, 2, BY));     /* 1 / 0 */
    pair(ADDq(X, 13, 0), WAITQ);
    pair(NOP, DIV(1, BY, 2, BY));     /* -1 / 0 */
    pair(ADDq(Y, 13, 0), WAITQ);
    pair(NOP, SQRT(2, BZ));
    pair(ADDq(Z, 13, 0), WAITQ);
    pair(NOP, SQRT(2, BW));           /* of the magnitude */
    pair(ADDq(W, 13, 0), WAITQ);
    pair(NOP, RSQRT(3, BX, 3, BY));   /* 8 / sqrt(16) */
    pair(ADDq(X, 14, 0), WAITQ);
    pair(NOP, DIV(3, BZ, 3, BW));     /* 1 / 3, rounded toward zero */
    pair(ADDq(Y, 14, 0), WAITQ);
    pair(MULAq(XYZW, 1), LNOP);       /* ACC = vf1 / 3 */
    pair(NOP, DIV(1, BX, 1, BX));     /* 1 */
    pair(MADDq(X, 15, 0), WAITQ);     /* ACC + 0 */
    run();
    CHECK(is(9, 0, -0.0f, 0, 0));
    CHECK(is(10, 0, -0.0f, 0, 0));
    CHECK(is(11, 2, -2, 0, 8));
    CHECK(is(12, 8, -8, 0, 32));
    CHECK(is_bits(13, 0x7FFFFFFF, 0xFFFFFFFF, bits(3), bits(4))); /* vf00's w is 1 */
    CHECK(is_bits(14, bits(2), 0x3EAAAAAA, 0, 0));
    CHECK(is_bits(15, 0x3EAAAAAA, 0, 0, 0));
}

static void check_efu(void) {
    reset();
    put(0, 3, 4, 12, 99);
    put(1, 1, 2, 3, 4);
    put(2, 0, 3, 4, 0);
    begin();
    pair(NOP, ELENG(1));
    pair(NOP, MFP(X, 9)); /* the old P */
    pair(NOP, WAITP);
    pair(NOP, MFP(Y, 9));
    pair(NOP, ESADD(2));
    pair(NOP, WAITP);
    pair(NOP, MFP(Z, 9));
    pair(NOP, ESUM(2));
    pair(NOP, WAITP);
    pair(NOP, MFP(W, 9));
    pair(NOP, ERCPR(2, BW));
    pair(NOP, WAITP);
    pair(NOP, MFP(X, 10));
    pair(NOP, ERLENG(3));
    pair(NOP, WAITP);
    pair(NOP, MFP(Y, 10));
    run();
    CHECK(is(9, 0, 13, 14, 10));
    CHECK(is_bits(10, bits(0.25f), 0x3E4CCCCC, 0, 0)); /* 1/5 rounded toward zero */
}

/* ---- Lower instructions ---- */
static void check_moves_and_memory(void) {
    int i;

    reset();
    put(0, 1, 2, 3, 4);
    put(1, 5, 6, 7, 8);
    put(20, 20, 21, 22, 23);
    put(21, 24, 25, 26, 27);
    begin();
    pair(NOP, MOVE(X | Z, 9, 1));
    pair(NOP, MR32(XYZW, 10, 1));
    pair(NOP, IADDIU(1, 0, 20));
    pair(NOP, LQI(XYZW, 11, 1));
    pair(NOP, LQI(X, 12, 1)); /* vi01 is 22 after it */
    pair(NOP, LQD(XYZW, 13, 1));
    pair(NOP, IADDIU(2, 0, 24));
    pair(NOP, SQI(XYZW, 1, 2));
    pair(NOP, SQI(Y, 2, 2));
    pair(NOP, SQD(W, 2, 2)); /* qword 25 again */
    pair(NOP, SQ(Z, 1, -4, 2));
    pair(NOP, LQ(XYZW, 14, -5, 2));
    pair(NOP, LQ(XYZW, 15, 0x3FF, 2)); /* 25 + 1023: the address wraps at 1024 quadwords */
    /* both halves read before either writes, and the upper's write wins */
    pair(ADD(XYZW, 16, 1, 2), MOVE(XYZW, 17, 16));
    pair(ADD(XYZW, 18, 1, 2), MOVE(XYZW, 18, 1));
    pair(ADD(X, 19, 1, 2), MOVE(XYZW, 19, 1));
    pair(ADD(XYZW, 20, 1, 1), LQ(XYZW, 21, 20, 0));
    pair(MUL(XYZW, 22, 20, 21), LNOP); /* waits for both */
    run();
    CHECK(is(9, 1, 0, 3, 0));
    CHECK(is(10, 2, 3, 4, 1));
    CHECK(is(11, 20, 21, 22, 23));
    CHECK(is(12, 24, 0, 0, 0));
    CHECK(is(13, 24, 25, 26, 27));
    CHECK(vi(1) == 21 && vi(2) == 25);
    for (i = 0; i < 4; i++) {
        CHECK(qword(24)[i] == bits((float)(i + 1)));
    }
    CHECK(qword(25)[0] == 0 && qword(25)[1] == bits(6) && qword(25)[2] == 0 && qword(25)[3] == bits(8));
    CHECK(qword(21)[2] == bits(3) && qword(21)[3] == bits(27));
    CHECK(is(14, 20, 21, 22, 23));
    CHECK(is(15, 1, 2, 3, 4));
    CHECK(is(16, 6, 8, 10, 12));
    CHECK(is(17, 0, 0, 0, 0));
    CHECK(is(18, 6, 8, 10, 12));
    CHECK(is(19, 6, 0, 0, 0)); /* the whole register is the upper's: the lower's write is dropped */
    CHECK(is(22, 40, 84, 132, 184));
}

static void check_integers(void) {
    reset();
    put_bits(0, 0x12345678, 0xFFFFFFFE, 7, 9);
    begin();
    pair(NOP, IADDIU(1, 0, 0x7FFF));
    pair(NOP, IADDIU(2, 1, 2)); /* 16 bits */
    pair(NOP, ISUBIU(3, 0, 1));
    pair(NOP, IADDI(4, 1, -16));
    pair(NOP, IADD(5, 1, 3));
    pair(NOP, ISUB(6, 3, 1));
    pair(NOP, IAND(7, 2, 3));
    pair(NOP, IOR(8, 1, 2));
    pair(NOP, MTIR(9, 1, BX));
    pair(NOP, MTIR(10, 1, BY));
    pair(NOP, MFIR(XYZW, 9, 10)); /* with its sign */
    pair(NOP, ILW(Z, 11, 0, 0));
    pair(NOP, ISW(Y | W, 10, 30, 0)); /* without */
    pair(NOP, IADDIU(12, 0, 30));
    pair(NOP, ILWR(W, 13, 12));
    pair(NOP, ISWR(X, 11, 12));
    pair(NOP, IADDIU(0, 0, 5)); /* vi00 stays 0 */
    run();
    CHECK(vi(1) == 0x7FFF && vi(2) == 0x8001 && vi(3) == 0xFFFF && vi(4) == 0x7FEF);
    CHECK(vi(5) == 0x7FFE && vi(6) == 0x8000 && vi(7) == 0x8001 && vi(8) == 0xFFFF);
    CHECK(vi(9) == 0x5678 && vi(10) == 0xFFFE);
    CHECK(is_bits(9, 0xFFFFFFFE, 0xFFFFFFFE, 0xFFFFFFFE, 0xFFFFFFFE));
    CHECK(vi(11) == 7 && vi(13) == 0xFFFE);
    CHECK(qword(30)[0] == 7 && qword(30)[1] == 0xFFFE && qword(30)[2] == 0 && qword(30)[3] == 0xFFFE);
}

static void check_branches(void) {
    uint32_t loop, call, target;

    reset();
    begin();
    pair(NOP, IADDIU(1, 0, 5));
    loop = pairs;
    pair(NOP, ISUBIU(1, 1, 1));
    nops(4);
    pair(NOP, IBNE(1, 0, (int32_t)loop - (int32_t)pairs - 1));
    pair(NOP, IADDIU(2, 2, 1)); /* the delay slot runs either way: 5 times */
    /* a subroutine */
    call = pairs;
    pair(NOP, BAL(3, 4));
    pair(NOP, IADDIU(4, 4, 1));
    pair(NOP, BRANCH(6));       /* back here */
    pair(NOP, IADDIU(4, 4, 2)); /* and its delay slot */
    pair(NOP, IADDIU(5, 0, 99)); /* never */
    pair(NOP, IADDIU(6, 0, 7));  /* the subroutine */
    pair(NOP, JR(3));
    pair(NOP, IADDIU(6, 6, 1));
    pair(NOP, IADDIU(5, 0, 99)); /* never */
    /* a branch right after the write of its register sees the value before */
    pair(NOP, IADDIU(7, 0, 1));
    nops(5);
    pair(NOP, ISUBIU(7, 7, 1));
    pair(NOP, IBEQ(7, 0, 2)); /* 1 still: not taken */
    pair(NOP, LNOP);
    pair(NOP, IADDIU(8, 0, 1)); /* so this runs */
    pair(NOP, ISUBIU(9, 0, 3));
    nops(4);
    pair(NOP, IBLTZ(9, 2));
    pair(NOP, LNOP);
    pair(NOP, IADDIU(10, 0, 99)); /* skipped */
    pair(NOP, IBGEZ(9, 2));
    pair(NOP, LNOP);
    pair(NOP, IADDIU(11, 0, 1)); /* not skipped */
    run();
    target = call + 2;
    CHECK(vi(1) == 0 && vi(2) == 5);
    CHECK(vi(3) == target && vi(4) == 3 && vi(5) == 0 && vi(6) == 8);
    CHECK(vi(7) == 0 && vi(8) == 1);
    CHECK(vi(10) == 0 && vi(11) == 1);
}

/* ---- Flags ---- */
static void check_clip(void) {
    reset();
    put(0, 5, -5, 0.5f, 0);
    put(1, -2, 0.5f, 3, -1); /* its w: 1, the magnitude counts */
    begin();
    pair(CLIPw(1, 2), LNOP); /* +x, -y: 0x09 */
    pair(NOP, LNOP);
    pair(NOP, LNOP);
    pair(NOP, FCAND(0xFFFFFF)); /* 3 cycles on: not yet */
    pair(NOP, IADDIU(2, 1, 0));
    pair(NOP, FCAND(0x000001)); /* there */
    pair(NOP, IADDIU(3, 1, 0));
    pair(NOP, FCAND(0x000006)); /* -x, +y: not set */
    pair(NOP, IADDIU(4, 1, 0));
    pair(CLIPw(2, 2), LNOP); /* -x, +z: 0x12, the one before moves up 6 bits */
    nops(3);
    pair(NOP, FCGET(5));
    pair(NOP, FCEQ(0x000252));
    pair(NOP, IADDIU(6, 1, 0));
    pair(NOP, FCSET(0xABCDEF));
    nops(3);
    pair(NOP, FCEQ(0xABCDEF));
    pair(NOP, IADDIU(7, 1, 0));
    pair(NOP, FCOR(0x543210));
    pair(NOP, IADDIU(8, 1, 0));
    pair(NOP, FCOR(0x543200));
    pair(NOP, IADDIU(9, 1, 0));
    run();
    CHECK(vi(2) == 0 && vi(3) == 1 && vi(4) == 0);
    CHECK(vi(5) == 0x252 && vi(6) == 1 && vi(7) == 1 && vi(8) == 1 && vi(9) == 0);
}

static void check_mac_flag(void) {
    reset();
    put(0, 1, 2, 3, 4);
    put(1, 1, 3, 2, 4);
    begin();
    pair(NOP, IADDIU(1, 0, 0xFF));
    pair(ADD(XYZW, 9, 1, 2), LNOP);  /* no Z, no S */
    nops(5);
    pair(SUB(XYZW, 9, 1, 2), LNOP);  /* 0 -1 1 0: Z of x and w, S of y */
    nops(2);
    pair(NOP, FMAND(2, 1)); /* 3 cycles on: still the ADD's */
    pair(NOP, FMAND(3, 1));
    run();
    CHECK(vi(2) == 0 && vi(3) == 0x49);
}

/* ---- Starting, ending, double buffers, XGKICK ---- */
/* a run leaves the caller's float mode as it was: the game's threads compute in the EE's */
static void check_float_mode(void) {
#if defined(__x86_64__)
    static const uint32_t modes[] = {PORT_MXCSR_EE, PORT_MXCSR_HOST};
    const uint32_t mine = __builtin_ia32_stmxcsr();

    for (int i = 0; i < 2; i++) {
        uint32_t after;

        reset();
        __builtin_ia32_ldmxcsr(modes[i]);
        run();
        after = __builtin_ia32_stmxcsr();
        __builtin_ia32_ldmxcsr(mine);
        CHECK((after & ~PORT_MXCSR_FLAGS) == modes[i]);
    }
#endif
}

static void check_runs(void) {
    static const uint64_t tag = 1ull << 60 | 1ull << 15 | 2; /* PACKED, one register, two loops, the end */
    uint32_t i;

    reset();
    vif_code(BASE(100));
    vif_code(OFFSET(50));
    vif_code(ITOP(7));
    pair(NOP, XTOP(1));
    pair(NOP, XITOP(2));
    pair(NOP | E_BIT, ISW(X, 1, 10, 0));
    pair(NOP, ISW(X, 2, 11, 0)); /* the pair after the E bit runs */
    pair(NOP, IADDIU(3, 0, 9));  /* where MSCNT goes on */
    pair(NOP | E_BIT, ISW(X, 3, 12, 0));
    pair(NOP, XTOP(4));
    pair(NOP, ISW(X, 4, 13, 0));
    pair(NOP | E_BIT, LNOP);
    pair(NOP, LNOP);
    upload_and_start(16);
    CHECK(qword(10)[0] == 100 && qword(11)[0] == 7 && qword(12)[0] == 0);
    vif_code(MSCNT);
    CHECK(qword(12)[0] == 9 && qword(13)[0] == 0);
    vif_code(MSCNT);
    CHECK(qword(13)[0] == 150); /* the second run's: TOP goes 100, 150, 100 */

    /* a packet that runs past the end of memory and on from its start */
    reset();
    memcpy(qword(1022), &tag, 8);
    for (i = 0; i < 4; i++) {
        qword(1023)[i] = 0x100 + i;
        qword(0)[i] = 0x200 + i;
    }
    pair(NOP, IADDIU(1, 0, 1022));
    pair(NOP | E_BIT, XGKICK(1));
    pair(NOP, LNOP);
    upload_and_start(0);
    CHECK(sent_path == 1 && sent_count == 1 && sent_bytes == 48);
    CHECK(memcmp(sent, &tag, 8) == 0 && memcmp(sent + 16, qword(1023), 16) == 0 && memcmp(sent + 32, qword(0), 16) == 0);
}

static void check_unknown(void) {
    reset();
    pair(up_special(0x30, XYZW, 0, 0), LNOP); /* no such instruction */
    pair(NOP | E_BIT, LNOP);
    pair(NOP, LNOP);
    stop_text[0] = 0;
    if (setjmp(stopped) == 0) {
        upload_and_start(0);
    }
    CHECK(strstr(stop_text, "unknown upper instruction") != NULL);
}

/* ---- VIF1 ---- */
static int qword_is(uint32_t address, uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    const uint32_t *q = qword(address);

    if (q[0] == x && q[1] == y && q[2] == z && q[3] == w) {
        return 1;
    }
    fprintf(stderr, "qword %u is %08X %08X %08X %08X\n", address, q[0], q[1], q[2], q[3]);
    return 0;
}

static void check_unpack(void) {
    static const uint32_t words[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    static const uint32_t row[4] = {100, 200, 300, 400}, col[4] = {11, 22, 33, 44};
    uint32_t data[2];

    reset();
    vif_code(STCYCL(1, 1));
    vif_code(UNPACK(V4_32, 2, 5));
    port_vif1_feed(words, 3); /* the data in pieces, as DMA tags split it */
    port_vif1_feed(words + 3, 5);
    CHECK(qword_is(5, 1, 2, 3, 4) && qword_is(6, 5, 6, 7, 8));

    data[0] = 0x80FF7F01; /* -128 -1 127 1 */
    vif_code(UNPACK(V4_8, 1, 7));
    port_vif1_feed(data, 1);
    CHECK(qword_is(7, 1, 127, (uint32_t)-1, (uint32_t)-128));
    vif_code(UNPACK(V4_8, 1, 7 | UNSIGNED));
    port_vif1_feed(data, 1);
    CHECK(qword_is(7, 1, 127, 255, 128));

    data[0] = 0xFFFF0002;
    data[1] = 0x00048000;
    vif_code(UNPACK(V4_16, 1, 8));
    port_vif1_feed(data, 2);
    CHECK(qword_is(8, 2, (uint32_t)-1, (uint32_t)-32768, 4));
    vif_code(UNPACK(V2_16, 1, 8));
    port_vif1_feed(data, 1);
    CHECK(qword(8)[0] == 2 && qword(8)[1] == (uint32_t)-1);
    vif_code(UNPACK(S_16, 2, 8 | UNSIGNED)); /* one value for all four fields */
    port_vif1_feed(data, 1);
    CHECK(qword_is(8, 2, 2, 2, 2) && qword_is(9, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF));
    data[0] = 0x8000 | 3 << 10 | 2 << 5 | 1;
    vif_code(UNPACK(V4_5, 1, 8));
    port_vif1_feed(data, 1);
    CHECK(qword_is(8, 8, 16, 24, 128));

    /* CL 3, WL 1: every third quadword is written */
    vif_code(STCYCL(3, 1));
    vif_code(UNPACK(V3_32, 2, 40));
    port_vif1_feed(words, 6);
    CHECK(qword(40)[0] == 1 && qword(40)[2] == 3 && qword_is(41, 0, 0, 0, 0) && qword_is(42, 0, 0, 0, 0));
    CHECK(qword(43)[0] == 4 && qword(43)[1] == 5 && qword(43)[2] == 6);

    /* the buffer at TOPS */
    vif_code(STCYCL(1, 1));
    vif_code(BASE(64));
    vif_code(OFFSET(32));
    vif_code(UNPACK(V4_32, 1, 2 | AT_TOPS));
    port_vif1_feed(words, 4);
    CHECK(qword_is(66, 1, 2, 3, 4));

    /* the mask: a field of data, of ROW, of COL and one left alone; then per quadword of the cycle */
    vif_code(STROW);
    port_vif1_feed(row, 4);
    vif_code(STCOL);
    port_vif1_feed(col, 4);
    data[0] = 0u << 0 | 1u << 2 | 2u << 4 | 3u << 6;
    vif_code(STMASK);
    port_vif1_feed(data, 1);
    put_bits(50, 9, 9, 9, 9);
    vif_code(UNPACK(V4_32 | MASKED, 1, 50));
    port_vif1_feed(words, 4);
    CHECK(qword_is(50, 1, 200, 11, 9));

    /* STMOD 1 adds ROW, 2 adds it and keeps the sum */
    vif_code(STMOD(1));
    vif_code(UNPACK(V4_32, 2, 52));
    port_vif1_feed(words, 8);
    CHECK(qword_is(52, 101, 202, 303, 404) && qword_is(53, 105, 206, 307, 408));
    vif_code(STMOD(2));
    vif_code(UNPACK(V4_32, 2, 52));
    port_vif1_feed(words, 8);
    CHECK(qword_is(52, 101, 202, 303, 404) && qword_is(53, 106, 208, 310, 412));
    vif_code(STMOD(0));

    /* CL 1, WL 2: a quadword of data, then one of the mask's own (here COL and ROW) */
    data[0] = 0x00 | 0x59 << 8; /* the first of the cycle: data; the second: ROW COL ROW ROW from the low bits up */
    vif_code(STMASK);
    port_vif1_feed(data, 1);
    vif_code(STROW);
    port_vif1_feed(row, 4);
    vif_code(STCYCL(1, 2));
    vif_code(UNPACK(V4_32 | MASKED, 4, 54));
    port_vif1_feed(words, 8);
    CHECK(qword_is(54, 1, 2, 3, 4) && qword_is(55, 100, 22, 300, 400));
    CHECK(qword_is(56, 5, 6, 7, 8) && qword_is(57, 100, 22, 300, 400));
}

static void check_direct(void) {
    uint32_t words[8];
    uint32_t i;

    reset();
    for (i = 0; i < 8; i++) {
        words[i] = 0x1000 + i;
    }
    vif_code(DIRECT(2));
    port_vif1_feed(words, 2); /* a quadword in two pieces */
    port_vif1_feed(words + 2, 6);
    CHECK(sent_path == 2 && sent_bytes == 32 && memcmp(sent, words, 32) == 0);
    vif_code(VIF(0, 0, 0)); /* and VIF1 reads codes again */
    vif_code(BASE(3));
    CHECK(sent_bytes == 32);
}

int main(void) {
    check_arithmetic();
    check_floats();
    check_conversions();
    check_i_register();
    check_divide();
    check_efu();
    check_moves_and_memory();
    check_integers();
    check_branches();
    check_clip();
    check_mac_flag();
    check_runs();
    check_float_mode();
    check_unknown();
    check_unpack();
    check_direct();
    if (failures == 0) {
        printf("vu1: OK\n");
    }
    return failures != 0;
}
