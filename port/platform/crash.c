/* A crash, said and shown (port/include/port/crash.h). The Windows report is Holyland's crash_report, by way of Citadel. */
#ifndef _WIN32
#define _GNU_SOURCE /* environ */
#endif
#include "port/crash.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/crash_note.h"
#include "port/log_file.h"
#include "port/platform.h"
#include "port/sanitize.h"

#define WHY "ER_CRASH_WHY" /* the page's words, in the environment of the program that shows it */
#define WHY_BYTES 1024

static int page_on, page_shown;

void port_crash_page_on(void) {
    page_on = 1;
}

/* The words of the run that crashed, taken out of the environment: the next start is a run like any other */
static const char *take_why(void) {
    static char why[WHY_BYTES];
    const char *given = getenv(WHY);

    if (given == NULL || given[0] == 0) {
        return NULL;
    }
    snprintf(why, sizeof(why), "%s", given);
#ifdef _WIN32
    _putenv(WHY "=");
#else
    unsetenv(WHY);
#endif
    return why;
}

#ifdef _WIN32
#include <windows.h>

int port_crash_page(const char *why) {
    static wchar_t program[4096], command[32768], words[WHY_BYTES];
    STARTUPINFOW start = {.cb = sizeof(start)};
    PROCESS_INFORMATION process;
    DWORD length = GetModuleFileNameW(NULL, program, 4096);

    port_log_file_end();
    if (!page_on || page_shown || length == 0 || length >= 4096) {
        return 0;
    }
    page_shown = 1;
    if (MultiByteToWideChar(CP_UTF8, 0, why, -1, words, WHY_BYTES) == 0) {
        wcscpy(words, L"unknown");
    }
    lstrcpynW(command, GetCommandLineW(), 32768);
    if (!SetEnvironmentVariableW(L"" WHY, words) ||
        !CreateProcessW(program, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process)) {
        return 0;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 1;
}

/* A crash on Windows says where it was (Holyland's crash_report): `llvm-addr2line -f -e eternal-ring.exe ADDRESS` names
   the place. A crash in a driver or a Vulkan layer is not in eternal-ring.exe: "module+offset" says which module. */
static void crash_where(const void *address, char *out, size_t size) {
    HMODULE module = NULL;
    char path[MAX_PATH] = "?";
    const char *name;

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)address, &module) &&
        module != NULL) {
        GetModuleFileNameA(module, path, sizeof(path));
    }
    name = strrchr(path, '\\');
    snprintf(out, size, "%s+0x%llx", name != NULL ? name + 1 : path,
             (unsigned long long)((const char *)address - (const char *)module));
}

/* the callers, unwound from each module's .pdata (no symbols here: llvm-addr2line names eternal-ring.exe's) */
static void crash_callers(const CONTEXT *crashed) {
#if defined(_M_X64) || defined(__x86_64__)
    CONTEXT context = *crashed;
    char where[MAX_PATH + 32];

    for (int depth = 0; depth < 32 && context.Rip != 0; depth++) {
        DWORD64 base = 0;
        PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, NULL);

        if (function == NULL) {
            context.Rip = *(DWORD64 *)context.Rsp; /* a leaf: the return address is on the stack */
            context.Rsp += 8;
        } else {
            void *handler_data = NULL;
            DWORD64 frame = 0;

            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler_data, &frame, NULL);
        }
        if (context.Rip == 0) {
            break;
        }
        crash_where((const void *)context.Rip, where, sizeof(where));
        fprintf(stderr, "[port]   called from %p (%s)\n", (void *)context.Rip, where);
    }
#else
    (void)crashed;
#endif
}

static LONG WINAPI crash_report(EXCEPTION_POINTERS *e) {
    static volatile LONG reported;
    char where[MAX_PATH + 32];

    if (InterlockedExchange(&reported, 1) != 0) {
        return EXCEPTION_CONTINUE_SEARCH; /* (said once) */
    }

    crash_where(e->ExceptionRecord->ExceptionAddress, where, sizeof(where));
    fprintf(stderr, "[port] crashed: exception 0x%08lx at %p (%s)\n", (unsigned long)e->ExceptionRecord->ExceptionCode,
            e->ExceptionRecord->ExceptionAddress, where);
    fprintf(stderr, "[port] on thread %lu%s%s\n", (unsigned long)GetCurrentThreadId(),
            port_crash_note()[0] ? ", which was " : " (no note of what it was doing)", port_crash_note());
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2) {
        fprintf(stderr, "[port] (a %s of %p)\n", e->ExceptionRecord->ExceptionInformation[0] ? "write" : "read",
                (void *)e->ExceptionRecord->ExceptionInformation[1]);
    }
    crash_callers(e->ContextRecord);
    port_log_file_end();
    if (page_on) {
        char why[MAX_PATH + 96];

        snprintf(why, sizeof(why), "exception 0x%08lX in %s", (unsigned long)e->ExceptionRecord->ExceptionCode, where);
        if (port_crash_page(why) && !IsDebuggerPresent()) {
            TerminateProcess(GetCurrentProcess(), e->ExceptionRecord->ExceptionCode); /* (no box of the system's as well) */
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* The game runs on fibers of our own (port/platform/fiber.c): a crash on one never reaches the unhandled exception
   filter, which Windows calls from a thread's start, so the program ended with 0xC0000005 and not a word. The
   game's code handles no exceptions (an integer division is int_divide.c's, which goes first), so one there is the
   end: said here, as the filter would. */
static LONG WINAPI crash_on_fiber(EXCEPTION_POINTERS *e) {
    switch (e->ExceptionRecord->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW:
        if (port_fiber_stack_has((const void *)(uintptr_t)e->ContextRecord->Rsp)) {
            return crash_report(e);
        }
        break;
    default:
        break;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void port_crash_signal(int number) {
    (void)number;
}

const char *port_crash_start(char **argv) {
    (void)argv; /* (the system keeps the command line) */
    SetUnhandledExceptionFilter(crash_report);
    AddVectoredExceptionHandler(0, crash_on_fiber); /* (last in line: int_divide.c's comes first) */
    return take_why();
}
#else
#include <signal.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif

/* (made at the start: a crash may be in the middle of malloc) */
static char **arguments, **surroundings;
static char why_variable[sizeof(WHY "=") + WHY_BYTES];

int port_crash_page(const char *why) {
    pid_t child;

    port_log_file_end();
    if (!page_on || page_shown || surroundings == NULL) {
        return 0;
    }
    page_shown = 1;
    strcpy(why_variable, WHY "=");
    strncat(why_variable, why, WHY_BYTES - 1);
    child = fork();
    if (child == 0) {
        sigset_t none;

        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        execve("/proc/self/exe", arguments, surroundings);
        _exit(127);
    }
    return child > 0;
}

static void crashed(int number, siginfo_t *info, void *context) {
    static volatile int reported;
    char why[64];

    (void)context;
    if (!page_shown && !__atomic_exchange_n(&reported, 1, __ATOMIC_SEQ_CST)) {
        fprintf(stderr, "[port] crashed: signal %d (%s) at %p\n", number, strsignal(number), info->si_addr);
        if (port_crash_note()[0] != 0) {
            fprintf(stderr, "[port] on a thread which was %s\n", port_crash_note());
        }
#ifdef __GLIBC__
        {
            void *callers[48];

            backtrace_symbols_fd(callers, backtrace(callers, 48), STDERR_FILENO);
        }
#endif
        port_log_file_end();
        snprintf(why, sizeof(why), "signal %d, %s", number, strsignal(number));
        port_crash_page(why);
    }
    signal(number, SIG_DFL);
    raise(number); /* (as it would have ended: the shell and the core dump say so) */
}

void port_crash_signal(int number) {
    struct sigaction action;

    memset(&action, 0, sizeof(action));
    action.sa_sigaction = crashed;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    sigaction(number, &action, NULL);
}

/* The surroundings of the page's program: ours and the words, which are filled in when there are some */
static void prepare_page(char **argv) {
    size_t count = 0;

    while (environ[count] != NULL) {
        count++;
    }
    arguments = argv;
    surroundings = calloc(count + 2, sizeof(*surroundings));
    if (surroundings != NULL) {
        surroundings[0] = why_variable;
        memcpy(&surroundings[1], environ, count * sizeof(*environ));
    }
}

const char *port_crash_start(char **argv) {
    const char *why = take_why();

    prepare_page(argv);
#if !PORT_ASAN /* (the sanitizer's own report says more) */
    static char stack[65536]; /* for a crash that is a full stack */
    const stack_t own = {.ss_sp = stack, .ss_size = sizeof(stack)};
#ifdef __GLIBC__
    void *first[1];

    (void)backtrace(first, 1); /* (its first call loads a library) */
#endif
    sigaltstack(&own, NULL);
    port_crash_signal(SIGSEGV);
    port_crash_signal(SIGBUS);
    port_crash_signal(SIGILL);
    port_crash_signal(SIGABRT);
#endif
    return why;
}
#endif
