/* The disc's own sound modules, interpreted (iop_oracle.h). Written from the MIPS I manual, the IRX files' own headers
   and ps2sdk's names for the kernel's exports. */
#include "iop_oracle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sd.h"
#include "spu2.h"

#define RAM_MASK (SOUND_IOP_RAM_SIZE - 1)
#define MODULE_START 0x20000u /* where the modules are loaded, one after the other */
#define STACK_TOP 0xE0000u    /* the threads' stacks, below the driver's heap */
#define STACK_SIZE 0x4000u
#define RETURN_ADDRESS 0x1FFFF0u /* where a call from here returns to */
#define TRAP 0xFC000000u         /* an import the host answers: | library << 16 | number */

int iop_oracle_errors;
uint64_t iop_oracle_instructions;
uint32_t iop_oracle_half_ring;
uint16_t oracle_registers[0x400];

static const SoundHost *host;
static uint8_t *ram;

static void fail(const char *what, uint32_t a, uint32_t b) {
    if (iop_oracle_errors++ < 10) {
        fprintf(stderr, "[oracle] %s %#x %#x\n", what, a, b);
    }
}

/* ---- The processor ------------------------------------------------------------------------------------------------- */
typedef struct {
    uint32_t r[32];
    uint32_t hi, lo;
    uint32_t pc;
} Cpu;

static Cpu cpu;
static void host_call(int library, int number);

static uint32_t load32(uint32_t a) {
    uint32_t v;

    memcpy(&v, ram + (a & RAM_MASK), 4);
    return v;
}

static void store32(uint32_t a, uint32_t v) {
    memcpy(ram + (a & RAM_MASK), &v, 4);
}

static int is_register(uint32_t a) {
    return (a & 0x1FFFFFFF) >= 0x1F800000;
}

static uint32_t io_load(uint32_t a, int size) {
    a &= 0x1FFFFFFF;
    if (a >= 0x1F900000 && a < 0x1F900800 && size == 2) {
        uint32_t r = a - 0x1F900000;

        /* the status register: no transfer is ever under way */
        return (r & 0x3FF) == 0x344 ? 0 : oracle_registers[r / 2];
    }
    return 0;
}

static void io_store(uint32_t a, uint32_t v, int size) {
    a &= 0x1FFFFFFF;
    if (a >= 0x1F900000 && a < 0x1F900800 && size == 2) {
        oracle_registers[(a - 0x1F900000) / 2] = (uint16_t)v;
    }
}

static uint32_t load(uint32_t a, int size) {
    uint16_t h;

    if (is_register(a)) {
        return io_load(a, size);
    }
    if (size == 1) {
        return ram[a & RAM_MASK];
    }
    if (size == 2) {
        memcpy(&h, ram + (a & RAM_MASK), 2);
        return h;
    }
    return load32(a);
}

static void store(uint32_t a, uint32_t v, int size) {
    uint16_t h = (uint16_t)v;

    if (is_register(a)) {
        io_store(a, v, size);
    } else if (size == 1) {
        ram[a & RAM_MASK] = (uint8_t)v;
    } else if (size == 2) {
        memcpy(ram + (a & RAM_MASK), &h, 2);
    } else {
        store32(a, v);
    }
}

/* An instruction that is no branch */
static void execute(uint32_t op) {
    uint32_t *r = cpu.r;
    int rs = op >> 21 & 31;
    int rt = op >> 16 & 31;
    int rd = op >> 11 & 31;
    int sa = op >> 6 & 31;
    uint32_t s = r[rs];
    uint32_t t = r[rt];
    uint32_t imm = (uint32_t)(int32_t)(int16_t)op;
    uint32_t a = s + imm;
    int n;

    switch (op >> 26) {
    case 0:
        switch (op & 63) {
        case 0x00: r[rd] = t << sa; break;
        case 0x02: r[rd] = t >> sa; break;
        case 0x03: r[rd] = (uint32_t)((int32_t)t >> sa); break;
        case 0x04: r[rd] = t << (s & 31); break;
        case 0x06: r[rd] = t >> (s & 31); break;
        case 0x07: r[rd] = (uint32_t)((int32_t)t >> (s & 31)); break;
        case 0x0D: fail("break", cpu.pc, op); break;
        case 0x10: r[rd] = cpu.hi; break;
        case 0x11: cpu.hi = s; break;
        case 0x12: r[rd] = cpu.lo; break;
        case 0x13: cpu.lo = s; break;
        case 0x18: {
            int64_t p = (int64_t)(int32_t)s * (int32_t)t;

            cpu.lo = (uint32_t)p;
            cpu.hi = (uint32_t)((uint64_t)p >> 32);
            break;
        }
        case 0x19: {
            uint64_t p = (uint64_t)s * t;

            cpu.lo = (uint32_t)p;
            cpu.hi = (uint32_t)(p >> 32);
            break;
        }
        case 0x1A:
            if (t == 0) {
                cpu.lo = (int32_t)s < 0 ? 1 : 0xFFFFFFFFu;
                cpu.hi = s;
            } else if (s == 0x80000000u && t == 0xFFFFFFFFu) {
                cpu.lo = s;
                cpu.hi = 0;
            } else {
                cpu.lo = (uint32_t)((int32_t)s / (int32_t)t);
                cpu.hi = (uint32_t)((int32_t)s % (int32_t)t);
            }
            break;
        case 0x1B:
            cpu.lo = t == 0 ? 0xFFFFFFFFu : s / t;
            cpu.hi = t == 0 ? s : s % t;
            break;
        case 0x20:
        case 0x21: r[rd] = s + t; break;
        case 0x22:
        case 0x23: r[rd] = s - t; break;
        case 0x24: r[rd] = s & t; break;
        case 0x25: r[rd] = s | t; break;
        case 0x26: r[rd] = s ^ t; break;
        case 0x27: r[rd] = ~(s | t); break;
        case 0x2A: r[rd] = (int32_t)s < (int32_t)t; break;
        case 0x2B: r[rd] = s < t; break;
        default: fail("no such instruction", cpu.pc, op); break;
        }
        break;
    case 0x08:
    case 0x09: r[rt] = a; break;
    case 0x0A: r[rt] = (int32_t)s < (int32_t)imm; break;
    case 0x0B: r[rt] = s < imm; break;
    case 0x0C: r[rt] = s & (op & 0xFFFF); break;
    case 0x0D: r[rt] = s | (op & 0xFFFF); break;
    case 0x0E: r[rt] = s ^ (op & 0xFFFF); break;
    case 0x0F: r[rt] = op << 16; break;
    case 0x20: r[rt] = (uint32_t)(int32_t)(int8_t)load(a, 1); break;
    case 0x21: r[rt] = (uint32_t)(int32_t)(int16_t)load(a, 2); break;
    case 0x22:
        n = (int)(a & 3);
        r[rt] = (t & (0x00FFFFFFu >> n * 8)) | load32(a & ~3u) << (24 - n * 8);
        break;
    case 0x23: r[rt] = load(a, 4); break;
    case 0x24: r[rt] = load(a, 1); break;
    case 0x25: r[rt] = load(a, 2); break;
    case 0x26:
        n = (int)(a & 3);
        r[rt] = (n == 0 ? 0 : t & (0xFFFFFFFFu << (32 - n * 8))) | load32(a & ~3u) >> n * 8;
        break;
    case 0x28: store(a, t, 1); break;
    case 0x29: store(a, t, 2); break;
    case 0x2A:
        n = (int)(a & 3);
        store32(a & ~3u, (n == 3 ? 0 : load32(a & ~3u) & (0xFFFFFF00u << n * 8)) | t >> (24 - n * 8));
        break;
    case 0x2B: store(a, t, 4); break;
    case 0x2E:
        n = (int)(a & 3);
        store32(a & ~3u, (n == 0 ? 0 : load32(a & ~3u) & (0xFFFFFFFFu >> (32 - n * 8))) | t << n * 8);
        break;
    default: fail("no such instruction", cpu.pc, op); break;
    }
    r[0] = 0;
}

/* One instruction, a branch with its delay slot */
static void step(void) {
    uint32_t pc = cpu.pc;
    uint32_t op = load32(pc);
    uint32_t *r = cpu.r;
    uint32_t s = r[op >> 21 & 31];
    uint32_t t = r[op >> 16 & 31];
    uint32_t target = pc + 4 + ((uint32_t)(int32_t)(int16_t)op << 2);
    int taken = -1; /* -1: not a branch */

    iop_oracle_instructions++;
    switch (op >> 26) {
    case 0:
        if ((op & 63) == 0x08 || (op & 63) == 0x09) {
            if ((op & 63) == 0x09) {
                r[op >> 11 & 31] = pc + 8;
            }
            target = s;
            taken = 1;
        }
        break;
    case 1:
        taken = (op >> 16 & 1) ? (int32_t)s >= 0 : (int32_t)s < 0;
        if (op >> 20 & 1) {
            r[31] = pc + 8;
        }
        break;
    case 2:
    case 3:
        if (op >> 26 == 3) {
            r[31] = pc + 8;
        }
        target = (pc & 0xF0000000u) | (op & 0x3FFFFFFu) << 2;
        taken = 1;
        break;
    case 4: taken = s == t; break;
    case 5: taken = s != t; break;
    case 6: taken = (int32_t)s <= 0; break;
    case 7: taken = (int32_t)s > 0; break;
    case 0x3F: /* TRAP: the import returns to its caller */
        cpu.pc = r[31];
        host_call(op >> 16 & 0xFF, op & 0xFFFF);
        return;
    default: break;
    }
    if (taken < 0) {
        execute(op);
        cpu.pc = pc + 4;
        return;
    }
    execute(load32(pc + 4));
    cpu.pc = taken ? target : pc + 8;
}

/* ---- Threads ------------------------------------------------------------------------------------------------------- */
/* Thread 0 is the caller's: the RPC thread, or an interrupt. The others run when it lets them: all that are awake, the
   lowest priority number first, each until it sleeps. */
#define THREADS 12
typedef struct {
    int used, started, asleep, wakeups, priority;
    uint32_t entry;
    Cpu cpu;
} Thread;
static Thread threads[THREADS];
static int current;
static int in_interrupt;

static void run_until_return(void) {
    uint64_t limit = iop_oracle_instructions + 200000000u;
    int thread = current;

    while (cpu.pc != RETURN_ADDRESS && threads[thread].used && !(thread != 0 && threads[thread].asleep)) {
        step();
        if (iop_oracle_instructions > limit) {
            fail("it does not return", cpu.pc, (uint32_t)thread);
            exit(1);
        }
    }
}

static void run_threads(void) {
    for (;;) {
        Cpu saved = cpu;
        int caller = current;
        int best = -1;
        int i;

        for (i = 1; i < THREADS; i++) {
            if (threads[i].used && threads[i].started && !threads[i].asleep &&
                (best < 0 || threads[i].priority < threads[best].priority)) {
                best = i;
            }
        }
        if (best < 0 || caller != 0) {
            return;
        }
        current = best;
        cpu = threads[best].cpu;
        run_until_return();
        if (cpu.pc == RETURN_ADDRESS) {
            threads[best].started = 0; /* it came to its end */
        }
        threads[best].cpu = cpu;
        current = caller;
        cpu = saved;
    }
}

static uint32_t guest_call(uint32_t address, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    Cpu saved = cpu;
    uint32_t sp = current == 0 && !in_interrupt ? STACK_TOP : cpu.r[29] - 256;
    uint32_t result;

    memset(&cpu, 0, sizeof(cpu));
    cpu.r[4] = a0;
    cpu.r[5] = a1;
    cpu.r[6] = a2;
    cpu.r[7] = a3;
    cpu.r[29] = sp - 64;
    cpu.r[31] = RETURN_ADDRESS;
    cpu.pc = address;
    run_until_return();
    result = cpu.r[2];
    cpu = saved;
    return result;
}

static void interrupt(uint32_t address, uint32_t argument) {
    int before = in_interrupt;

    if (!before) {
        cpu.r[29] = STACK_TOP - 0x800;
    }
    in_interrupt = 1;
    guest_call(address, argument, 0, 0, 0);
    in_interrupt = before;
}

/* ---- Modules ---------------------------------------------------------------------------------------------------------- */
enum { LIB_NONE, LIB_LIBSD, LIB_CDVDMAN, LIB_SYSMEM, LIB_INTRMAN, LIB_IOMAN, LIB_LOADCORE, LIB_SIFCMD, LIB_SIFMAN,
       LIB_SYSCLIB, LIB_THBASE, LIB_TIMRMAN, LIB_STDIO, LIB_COUNT };
static const char *const library_names[LIB_COUNT] = {"",        "libsd",  "cdvdman", "sysmem", "intrman", "ioman", "loadcore",
                                                     "sifcmd",  "sifman", "sysclib", "thbase", "timrman", "stdio"};

#define MODULES 4
typedef struct {
    uint32_t base;
    uint32_t text_size;
    uint32_t entry;
    char exports[9];
    uint32_t export_table;
} Module;
static Module modules[MODULES];
static int module_count;
static uint32_t module_end;

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The relocations (MIPS REL): a word is moved by the base, a HI16 with the LO16 that follows it */
static void relocate(const uint8_t *rel, uint32_t bytes, uint32_t base) {
    uint32_t high[64];
    int highs = 0;
    uint32_t i;

    for (i = 0; i + 8 <= bytes; i += 8) {
        uint32_t at = base + get32(rel + i);
        uint32_t type = rel[i + 4];
        uint32_t word = load32(at);

        if (type == 2) {
            store32(at, word + base);
        } else if (type == 4) {
            store32(at, (word & 0xFC000000u) | ((word + (base >> 2)) & 0x3FFFFFFu));
        } else if (type == 5) {
            if (highs < 64) {
                high[highs++] = at;
            }
        } else if (type == 6) {
            uint32_t low = (uint32_t)(int32_t)(int16_t)word;
            int k;

            for (k = 0; k < highs; k++) {
                uint32_t upper = load32(high[k]);
                uint32_t value = (upper << 16) + low + base;

                store32(high[k], (upper & 0xFFFF0000u) | ((value + 0x8000u) >> 16));
            }
            highs = 0;
            store32(at, (word & 0xFFFF0000u) | ((low + base) & 0xFFFFu));
        } else {
            fail("no such relocation", at, type);
        }
    }
}

static Module *module_load(const char *path) {
    uint32_t lsn;
    uint32_t size;
    uint8_t *file;
    Module *m = &modules[module_count];
    const uint8_t *ph;
    const uint8_t *sh;
    uint32_t base = module_end;
    uint32_t o;
    int i;

    if (module_count == MODULES || !host->disc_find(path, &lsn, &size) ||
        (file = malloc((size_t)size + 2048)) == NULL) {
        fail("no module", (uint32_t)module_count, 0);
        return NULL;
    }
    if (!host->disc_read(lsn, (size + 2047) / 2048, file)) {
        fail("cannot read a module", lsn, size);
        free(file);
        return NULL;
    }
    ph = file + get32(file + 0x1C) + 32; /* the second program header is the module's one segment */
    memcpy(ram + base, file + get32(ph + 4), get32(ph + 16));
    memset(ram + base + get32(ph + 16), 0, get32(ph + 20) - get32(ph + 16));
    sh = file + get32(file + 0x20);
    memset(m, 0, sizeof(*m));
    m->base = base;
    m->entry = base + get32(file + 0x18);
    for (i = 0; i < (file[0x30] | file[0x31] << 8); i++, sh += 40) {
        if (get32(sh + 4) == 9) {
            relocate(file + get32(sh + 16), get32(sh + 20), base);
        } else if (get32(sh + 4) == 1 && m->text_size == 0) {
            m->text_size = get32(sh + 20);
        }
    }
    module_end = (base + get32(ph + 20) + 0xFFF) & ~0xFFFu;
    free(file);

    for (o = base; o + 20 < base + m->text_size; o += 4) {
        char name[9] = {0};
        uint32_t stub;

        if (load32(o) == 0x41C00000u) {
            memcpy(m->exports, ram + o + 12, 8);
            m->export_table = o + 20;
        }
        if (load32(o) != 0x41E00000u) {
            continue;
        }
        memcpy(name, ram + o + 12, 8);
        for (stub = o + 20; load32(stub) != 0; stub += 8) {
            uint32_t number = load32(stub + 4) & 0xFFFF;
            int k;

            for (k = 0; k < module_count; k++) {
                if (strcmp(modules[k].exports, name) == 0) {
                    /* j export; nop */
                    store32(stub, 0x08000000u | (load32(modules[k].export_table + number * 4) & 0xFFFFFFFu) >> 2);
                    store32(stub + 4, 0);
                    break;
                }
            }
            if (k < module_count) {
                continue;
            }
            for (k = 1; k < LIB_COUNT && strcmp(library_names[k], name) != 0; k++) {
            }
            if (k == LIB_COUNT) {
                fail("no such library for the import at", stub - base, number);
                k = 0;
            }
            store32(stub, TRAP | (uint32_t)k << 16 | number);
        }
    }
    module_count++;
    return m;
}

/* ---- The kernel and libsd ------------------------------------------------------------------------------------------- */
static uint32_t transfer_callback[2];
static uint32_t timer_handler;
static uint32_t timer_argument;
static uint32_t timer_compare;
static uint32_t microseconds;

static int call_transfer_callback(int core) {
    interrupt(transfer_callback[core], 0);
    run_threads();
    return 1;
}

static int transfer_callback_0(void *data) {
    (void)data;
    return call_transfer_callback(0);
}

static int transfer_callback_1(void *data) {
    (void)data;
    return call_transfer_callback(1);
}

static const char *caller_module(void) {
    int i;

    for (i = 0; i < module_count; i++) {
        if (cpu.r[31] >= modules[i].base && cpu.r[31] < modules[i].base + modules[i].text_size) {
            return modules[i].exports[0] == 0 ? "FSIOPSND" : "MODHSYN";
        }
    }
    return "?";
}

static uint32_t libsd_call(int number, const uint32_t *a) {
    uint16_t entry = (uint16_t)a[0];

    switch (number) {
    case 4: return (uint32_t)sd_init((int)a[0]);
    case 5: sd_set_param(entry, (uint16_t)a[1]); return 0;
    case 6: return sd_get_param(entry);
    case 7: sd_set_switch(entry, a[1]); return 0;
    case 8: return sd_get_switch(entry);
    case 9: sd_set_addr(entry, a[1]); return 0;
    case 10: return sd_get_addr(entry);
    case 11: sd_set_core_attr(entry, (uint16_t)a[1]); return 0;
    case 13: return sd_note2pitch((uint16_t)a[0], (uint16_t)a[1], (uint16_t)a[2], (short)a[3]);
    case 17: return (uint32_t)sd_voice_trans((int16_t)a[0], (uint16_t)a[1], a[2], a[3], load32(cpu.r[29] + 16));
    case 18: return (uint32_t)sd_block_trans((int16_t)a[0], (uint16_t)a[1], a[2], a[3]);
    case 19: return (uint32_t)sd_voice_trans_status((int16_t)a[0], (int16_t)a[1]);
    case 20: return sd_block_trans_status((int16_t)a[0], (int16_t)a[1]);
    case 21:
        transfer_callback[a[0] & 1] = a[1];
        sd_set_trans_callback((int)(a[0] & 1), a[1] == 0 ? NULL : (a[0] & 1) ? transfer_callback_1 : transfer_callback_0);
        return 0;
    case 23: {
        spu2_sd_effect_attr attr;

        memcpy(&attr, ram + (a[1] & RAM_MASK), sizeof(attr));
        return (uint32_t)sd_set_effect_attr((int)a[0], &attr);
    }
    case 25: return (uint32_t)sd_clear_effect_work_area((int)a[0], (int)a[1], (int)a[2]);
    default: fail("libsd call", (uint32_t)number, cpu.r[31]); return 0;
    }
}

static uint32_t thread_call(int number, const uint32_t *a) {
    int i;

    switch (number) {
    case 4: /* CreateThread: attributes, option, entry, stack, priority */
        for (i = 1; i < THREADS && threads[i].used; i++) {
        }
        if (i == THREADS) {
            fail("no thread left", 0, 0);
            return 0xFFFFFFFFu;
        }
        memset(&threads[i], 0, sizeof(threads[i]));
        threads[i].used = 1;
        threads[i].entry = load32(a[0] + 8);
        threads[i].priority = (int)load32(a[0] + 16);
        return (uint32_t)i;
    case 5: threads[a[0] % THREADS].used = 0; return 0;
    case 6: {
        Thread *t = &threads[a[0] % THREADS];

        memset(&t->cpu, 0, sizeof(t->cpu));
        t->cpu.pc = t->entry;
        t->cpu.r[4] = a[1];
        t->cpu.r[29] = STACK_TOP - a[0] % THREADS * STACK_SIZE - 64;
        t->cpu.r[31] = RETURN_ADDRESS;
        t->started = 1;
        t->asleep = 0;
        t->wakeups = 0;
        run_threads();
        return 0;
    }
    case 8: cpu.pc = RETURN_ADDRESS; return 0;
    case 14: threads[a[0] % THREADS].priority = (int)a[1]; return 0;
    case 20: return (uint32_t)current;
    case 24:
        if (threads[current].wakeups > 0) {
            threads[current].wakeups--;
        } else if (current == 0) {
            run_threads();
        } else {
            threads[current].asleep = 1;
        }
        return 0;
    case 25:
    case 26: {
        Thread *t = &threads[a[0] % THREADS];

        if (t->asleep) {
            t->asleep = 0;
        } else {
            t->wakeups++;
        }
        if (!in_interrupt) {
            run_threads();
        }
        return 0;
    }
    case 27: {
        int had = threads[a[0] % THREADS].wakeups;

        threads[a[0] % THREADS].wakeups = 0;
        return (uint32_t)had;
    }
    case 34: /* GetSystemTime: it moves on with each look, for the loops that wait */
        microseconds += 5;
        store32(a[0], microseconds);
        store32(a[0] + 4, 0);
        return 0;
    case 40: /* SysClock2USec */
        store32(a[1], load32(a[0]) / 1000000);
        store32(a[2], load32(a[0]) % 1000000);
        return 0;
    default: fail("thbase call", (uint32_t)number, cpu.r[31]); return 0;
    }
}

static void host_call(int library, int number) {
    uint32_t a[4] = {cpu.r[4], cpu.r[5], cpu.r[6], cpu.r[7]};
    uint32_t result = 0;

    switch (library) {
    case LIB_LIBSD: {
        const char *before = sd_trace_module(caller_module());

        result = libsd_call(number, a);
        sd_trace_module(before);
        break;
    }
    case LIB_THBASE: result = thread_call(number, a); break;
    case LIB_CDVDMAN:
        if (number == 6) { /* sceCdRead: sector, count, buffer */
            uint32_t sectors = a[1];

            if (iop_oracle_half_ring != 0 && sectors > iop_oracle_half_ring && sectors % iop_oracle_half_ring == 1) {
                sectors--;
            }

            result = (uint32_t)host->disc_read(a[0], sectors, ram + (a[2] & RAM_MASK));
        } else if (number == 13) {
            result = 2; /* SCECdComplete */
        } else if (number != 11) {
            fail("cdvdman call", (uint32_t)number, 0);
        }
        break;
    case LIB_SYSMEM:
        if (number == 4) {
            result = (uint32_t)host->iop_alloc((int)a[1]);
        } else {
            result = (uint32_t)host->iop_free((int)a[0]);
        }
        break;
    case LIB_INTRMAN:
        if (number == 4) { /* RegisterIntrHandler: number, mode, handler, argument */
            timer_handler = a[2];
            timer_argument = a[3];
        }
        break;
    case LIB_TIMRMAN:
        if (number == 4) {
            result = 1;
        } else if (number == 11) {
            timer_compare = a[1];
        } else if (number == 8) { /* GetTimerStatus: the counter reached the compare value */
            result = 0x800;
        }
        break;
    case LIB_SYSCLIB:
        if (number == 23) {
            memmove(ram + (a[0] & RAM_MASK), ram + (a[1] & RAM_MASK), strlen((char *)ram + (a[1] & RAM_MASK)) + 1);
            result = a[0];
        } else {
            fail("sysclib call", (uint32_t)number, 0);
        }
        break;
    case LIB_LOADCORE:
    case LIB_SIFMAN:
    case LIB_STDIO: break;
    default: fail("a call to a library that is not here", (uint32_t)library, (uint32_t)number); break;
    }
    cpu.r[2] = result;
}

/* ---- The target ------------------------------------------------------------------------------------------------------ */
/* FSIOPSND's functions, by their place in the module (its symbol table names them) */
#define FS_RPC_FUNCTION 0x11A4u  /* fsSndrFunc(function, data) */
#define FS_RPC_ARGUMENT 0x13E70u /* gRpcArg */

static Module *driver;
static uint64_t tick_due;

static void oracle_reset(const SoundHost *with) {
    host = with;
    ram = with->iop_ram;
    memset(threads, 0, sizeof(threads));
    threads[0].used = threads[0].started = 1;
    memset(modules, 0, sizeof(modules));
    module_count = 0;
    module_end = MODULE_START;
    current = in_interrupt = 0;
    timer_handler = 0;
    transfer_callback[0] = transfer_callback[1] = 0;
    microseconds = 0;
    iop_oracle_errors = 0;
    iop_oracle_instructions = 0;
}

static void oracle_init(const SoundHost *with) {
    /* the port's own start: the SPU2, libsd and its tables from the disc */
    sound_init(with);
    oracle_reset(with);
    if (module_load("IOP/MODMIDI.IRX") == NULL || module_load("IOP/MODHSYN.IRX") == NULL) {
        exit(1);
    }
    driver = module_load("IOP/FSIOPSND.IRX");
    if (driver == NULL) {
        exit(1);
    }
}

static int oracle_call(uint32_t function, const void *send, int send_size, void *receive, int receive_size) {
    uint32_t argument = driver->base + FS_RPC_ARGUMENT;
    uint32_t reply;
    int had_timer = timer_handler != 0;

    sd_set_time_now();
    memcpy(ram + argument, send, (size_t)send_size);
    reply = guest_call(driver->base + FS_RPC_FUNCTION, function, argument, 0, 0);
    run_threads();
    memcpy(receive, ram + (reply & RAM_MASK), (size_t)receive_size);
    if (!had_timer && timer_handler != 0) {
        /* the timer counts the video signal's lines */
        tick_due = spu2_time() * SOUND_TICK_DEN + (uint64_t)timer_compare * SOUND_TICK_NUM / 66;
    }
    return receive_size;
}

static void oracle_render(int16_t *out, int frames) {
    while (frames > 0) {
        uint64_t now = spu2_time();
        uint64_t due = (tick_due + SOUND_TICK_DEN - 1) / SOUND_TICK_DEN;
        int count = frames;

        if (timer_handler != 0) {
            if (due <= now) {
                sd_set_time_now();
                interrupt(timer_handler, timer_argument);
                run_threads();
                tick_due += (uint64_t)timer_compare * SOUND_TICK_NUM / 66;
                continue;
            }
            if (due - now < (uint64_t)count) {
                count = (int)(due - now);
            }
        }
        spu2_render(out, count);
        out += count * 2;
        frames -= count;
    }
}

const RigTarget iop_oracle = {oracle_init, oracle_call, oracle_render};

/* ---- LIBSD.IRX itself --------------------------------------------------------------------------------------------------- */
int iop_oracle_libsd_start(const SoundHost *with) {
    oracle_reset(with);
    memset(oracle_registers, 0, sizeof(oracle_registers));
    return module_load("IOP/LIBSD.IRX") != NULL;
}

uint32_t iop_oracle_libsd(int export_number, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    return guest_call(load32(modules[0].export_table + (uint32_t)export_number * 4), a0, a1, a2, a3);
}
