/* --float-check: says where the game's code does a float operation the PC answers otherwise than the EE.

   The EE's float unit has no infinities and no NaNs: x / 0 is the largest number (0 / 0 too), a root of a negative
   number is that of its size, a number too large for an int becomes the largest int. SSE gives an infinity, a NaN or
   INT_MIN. This lets SSE trap for them on the game's threads, writes each place down once (llvm-addr2line has its
   line), and goes on with SSE's answer. For tests: slow where such an operation is done often. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "port/dev_options.h"

#include <stdint.h>
#include <stdio.h>

#if defined(__x86_64__)

#define SSE_INVALID 0x0080u /* the mask bits of MXCSR; the flags are 7 bits below */
#define SSE_DIVIDE 0x0200u
#define SSE_CHECKED (SSE_INVALID | SSE_DIVIDE)
#define TRAP_FLAG 0x100u

static uint64_t places[512];
static int place_count;

static void note(uint64_t at, int divide) {
    for (int i = 0; i < place_count; i++) {
        if (places[i] == at) {
            return;
        }
    }
    if (place_count == (int)(sizeof(places) / sizeof(places[0]))) {
        return;
    }
    places[place_count++] = at;
    fprintf(stderr, "[port] float check: %s at %p\n", divide ? "division by zero" : "not a number, or too large for an int",
            (void *)(uintptr_t)at);
}

#ifdef _WIN32
#include <windows.h>

static LONG CALLBACK float_handler(EXCEPTION_POINTERS *info) {
    CONTEXT *c = info->ContextRecord;
    DWORD code = info->ExceptionRecord->ExceptionCode;

    if (code == EXCEPTION_FLT_INVALID_OPERATION || code == EXCEPTION_FLT_DIVIDE_BY_ZERO ||
        code == STATUS_FLOAT_MULTIPLE_TRAPS || code == STATUS_FLOAT_MULTIPLE_FAULTS) {
        note(c->Rip, (c->MxCsr & (SSE_DIVIDE >> 7)) != 0 && (c->MxCsr & (SSE_INVALID >> 7)) == 0);
        /* the one instruction again without the trap, then the trap once more */
        c->MxCsr = (c->MxCsr | SSE_CHECKED) & ~0x3Fu;
        c->FltSave.MxCsr = c->MxCsr;
        c->EFlags |= TRAP_FLAG;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == EXCEPTION_SINGLE_STEP) {
        c->MxCsr &= ~(SSE_CHECKED | 0x3Fu);
        c->FltSave.MxCsr = c->MxCsr;
        c->EFlags &= ~TRAP_FLAG;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void install(void) {
    AddVectoredExceptionHandler(1, float_handler);
}
#else
#include <signal.h>
#include <string.h>
#include <ucontext.h>

static struct sigaction before;

static void float_handler(int sig, siginfo_t *si, void *context) {
    ucontext_t *uc = context;
    greg_t *g = uc->uc_mcontext.gregs;
    uint32_t *mxcsr = &uc->uc_mcontext.fpregs->mxcsr;

    if (sig == SIGTRAP) {
        *mxcsr &= ~(SSE_CHECKED | 0x3Fu);
        g[REG_EFL] &= ~(greg_t)TRAP_FLAG;
    } else if (si->si_code == FPE_FLTINV || si->si_code == FPE_FLTDIV) {
        note((uint64_t)g[REG_RIP], si->si_code == FPE_FLTDIV);
        *mxcsr = (*mxcsr | SSE_CHECKED) & ~0x3Fu;
        g[REG_EFL] |= TRAP_FLAG;
    } else {
        before.sa_sigaction(sig, si, context); /* an integer division (port_int_divide_init) */
    }
}

static void install(void) {
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = float_handler;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGFPE, &sa, &before);
    sigaction(SIGTRAP, &sa, NULL);
}
#endif

void port_dev_float_check(void) {
    static int installed;

    if (!installed) {
        installed = 1;
        install();
    }
    __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() & ~(SSE_CHECKED | 0x3Fu));
}
#else
void port_dev_float_check(void) {
}
#endif
