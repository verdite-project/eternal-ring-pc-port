/* A crash, said and shown (port/include/port/crash.h). The Windows report is Holyland's crash_report, by way of Citadel. */
#ifndef _WIN32
#define _GNU_SOURCE /* environ */
#endif
#include "port/crash.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/crash_note.h"
#include "port/log_file.h"
#include "port/platform.h"
#include "port/sanitize.h"

#define WHY "ER_CRASH_WHY" /* the page's words, in the environment of the program that shows it */
#define WHY_BYTES 1024

/* Nothing here may wait for ever: another thread may hold any lock at that moment, stdio's and malloc's too, and stay
   where it is. What is said goes past stdio, and after LATE_SECONDS the page is started whatever the report is doing. */
#define LATE_SECONDS 5

static int page_on;
static int page_shown;           /* taken by the first who starts it */
static char why_now[WHY_BYTES] = "it crashed, and could not say where";

static char words[WHY_BYTES];    /* port_crash_words */

static void say(const char *format, ...);

void port_crash_words(const char *text) {
    snprintf(words, sizeof(words), "%s", text);
}

void port_crash_page_on(void) {
    page_on = 1;
}

static int take_page(void) {
    return page_on && !__atomic_exchange_n(&page_shown, 1, __ATOMIC_SEQ_CST);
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
#include <io.h>
#include <process.h>
#include <signal.h>
#include <windows.h>

static void write_stderr(const char *text, int length) {
    (void)_write(2, text, (unsigned)length);
}

static int start_page(const char *why) {
    static wchar_t program[4096], command[32768], wide_why[WHY_BYTES];
    STARTUPINFOW start = {.cb = sizeof(start)};
    PROCESS_INFORMATION process;
    DWORD length = GetModuleFileNameW(NULL, program, 4096);

    if (length == 0 || length >= 4096 || !take_page()) {
        return 0;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, why, -1, wide_why, WHY_BYTES) == 0) {
        wcscpy(wide_why, L"unknown");
    }
    lstrcpynW(command, GetCommandLineW(), 32768);
    if (!SetEnvironmentVariableW(L"" WHY, wide_why) ||
        !CreateProcessW(program, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process)) {
        return 0;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 1;
}

int port_crash_page(const char *why) {
    port_log_file_end();
    return start_page(why);
}

/* Two threads that wait from the start (one could not be made in the middle of a crash) for a report that does not come
   to its end: the first starts the page, the second ends the program, should that hang too. */
static HANDLE crashing;

static unsigned __stdcall late(void *last) {
    WaitForSingleObject(crashing, INFINITE);
    Sleep((LATE_SECONDS + (last != NULL ? 3 : 0)) * 1000);
    if (IsDebuggerPresent()) {
        return 0;
    }
    if (last == NULL) {
        start_page(why_now);
    }
    TerminateProcess(GetCurrentProcess(), EXCEPTION_NONCONTINUABLE_EXCEPTION);
    return 0;
}

static void watch_reports(void) {
    crashing = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (int i = 0; crashing != NULL && i < 2; i++) {
        /* (CreateThread is the PS2 kernel's here, port/platform/kernel.c) */
        uintptr_t thread =
            _beginthreadex(NULL, 0x10000, late, i == 0 ? NULL : &crashing, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);

        if (thread != 0) {
            CloseHandle((HANDLE)thread);
        }
    }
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
        say("[port]   called from %p (%s)\n", (void *)context.Rip, where);
    }
#else
    (void)crashed;
#endif
}

#define GCC_THROW 0x20474343   /* a C++ exception on its way, by the compiler's own code (libunwind, libgcc) */
#define GAVE_UP 0x40000015     /* STATUS_FATAL_APP_EXIT: ours, for abort() */

static LONG WINAPI crash_report(EXCEPTION_POINTERS *e) {
    static volatile LONG reporter; /* the thread whose crash is told of */
    LONG self = (LONG)GetCurrentThreadId(), first;
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
    char where[MAX_PATH + 32];

    /* nobody takes it: the throw returns and calls std::terminate, which knows what it is and comes back by abort() (as the
       C runtime's own filter has it) */
    if (r->ExceptionCode == GCC_THROW && (r->ExceptionFlags & EXCEPTION_NONCONTINUABLE) == 0) {
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    first = InterlockedCompareExchange(&reporter, self, 0);
    if (first == self) { /* the report itself crashed, or it is over and the system asks again */
        if (start_page(why_now) && !IsDebuggerPresent()) {
            TerminateProcess(GetCurrentProcess(), r->ExceptionCode);
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (first != 0) { /* another thread is at it, and ends the program: not before it is done */
        Sleep((LATE_SECONDS + 5) * 1000);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (page_on && crashing != NULL) {
        SetEvent(crashing);
    }
    port_log_file_last_words();
    crash_where(r->ExceptionAddress, where, sizeof(where));
    if (r->ExceptionCode == GAVE_UP) {
        snprintf(why_now, sizeof(why_now), "%s", words[0] != 0 ? words : "the program gave up");
        say("[port] crashed: %s\n", why_now);
    } else {
        snprintf(why_now, sizeof(why_now), "exception 0x%08lX in %s", (unsigned long)r->ExceptionCode, where);
        say("[port] crashed: exception 0x%08lx at %p (%s)\n", (unsigned long)r->ExceptionCode, r->ExceptionAddress, where);
    }
    say("[port] on thread %lu%s%s\n", (unsigned long)self,
        port_crash_note()[0] ? ", which was " : " (no note of what it was doing)", port_crash_note());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        say("[port] (a %s of %p)\n", r->ExceptionInformation[0] ? "write" : "read", (void *)r->ExceptionInformation[1]);
    }
    crash_callers(e->ContextRecord);
    if (port_crash_page(why_now) && !IsDebuggerPresent()) {
        TerminateProcess(GetCurrentProcess(), r->ExceptionCode); /* (no box of the system's as well) */
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* 1: the address is in the system's code, a driver's, an overlay's */
static int is_anothers(const void *address) {
    HMODULE module = NULL;

    return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              (LPCSTR)address, &module) &&
           module != GetModuleHandleA(NULL);
}

/* The game runs on fibers of our own (port/platform/fiber.c): a crash on one never reaches the unhandled exception
   filter, which Windows calls from a thread's start, so the program ended with 0xC0000005 and not a word. The
   game's code handles no exceptions (an integer division is int_divide.c's, which goes first), so one there is the
   end: said here, as the filter would. Another's code called from there may well handle its own (IsBadReadPtr is made of
   one): it is asked first, and what nobody takes comes to crash_unhandled. */
static LONG WINAPI crash_on_fiber(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_STACK_OVERFLOW &&
        is_anothers(e->ExceptionRecord->ExceptionAddress)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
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

/* abort(), and with it std::terminate: no exception of the system's, so no filter hears of it, and the program was gone
   without a word */
static void gave_up(int number) {
    CONTEXT context;
    EXCEPTION_RECORD record = {.ExceptionCode = GAVE_UP, .ExceptionFlags = EXCEPTION_NONCONTINUABLE};
    EXCEPTION_POINTERS e = {&record, &context};

    (void)number;
    RtlCaptureContext(&context);
#if defined(_M_X64) || defined(__x86_64__)
    record.ExceptionAddress = (void *)(uintptr_t)context.Rip;
#endif
    crash_report(&e);
}

static long crash_unhandled(void *exception_pointers) {
    return crash_report(exception_pointers);
}

void port_crash_signal(int number) {
    (void)number;
}

const char *port_crash_start(char **argv) {
    (void)argv; /* (the system keeps the command line) */
    SetUnhandledExceptionFilter(crash_report);
    AddVectoredExceptionHandler(0, crash_on_fiber); /* (last in line: int_divide.c's comes first) */
    port_fiber_unhandled = crash_unhandled;
    signal(SIGABRT, gave_up);
    port_crash_exceptions();
    watch_reports();
    return take_why();
}
#else
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif

/* The handler calls only what a signal handler may (signal-safety(7)), with glibc's snprintf and backtrace, which take
   no lock once backtrace has been called. */

/* (made at the start: a crash may be in the middle of malloc) */
static char **arguments, **surroundings;
static char why_variable[sizeof(WHY "=") + WHY_BYTES];

/* (a pipe that nobody empties any more is not waited for) */
static int stderr_has_room(void) {
    struct pollfd p = {.fd = STDERR_FILENO, .events = POLLOUT};

    return poll(&p, 1, 500) == 1 && (p.revents & POLLOUT) != 0;
}

static void write_stderr(const char *text, int length) {
    if (stderr_has_room()) {
        (void)!write(STDERR_FILENO, text, (size_t)length);
    }
}

/* fork() takes the locks of malloc and stdio for the child's sake; the child here only starts a program */
static pid_t fork_alone(void) {
#if defined(__GLIBC__) && __GLIBC_PREREQ(2, 34)
    return _Fork();
#else
    return fork();
#endif
}

static int start_page(const char *why) {
    pid_t child;

    if (surroundings == NULL || !take_page()) {
        return 0;
    }
    strcpy(why_variable, WHY "=");
    strncat(why_variable, why, WHY_BYTES - 1);
    child = fork_alone();
    if (child == 0) {
        sigset_t none;

        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        execve("/proc/self/exe", arguments, surroundings);
        _exit(127);
    }
    return child > 0;
}

int port_crash_page(const char *why) {
    port_log_file_end();
    return start_page(why);
}

/* SIGALRM: the report did not come to its end */
static void overdue(int number) {
    (void)number;
    start_page(why_now);
    raise(SIGKILL);
}

static void limit_the_report(void) {
    sigset_t alarm_only;

    signal(SIGALRM, overdue);
    sigemptyset(&alarm_only);
    sigaddset(&alarm_only, SIGALRM);
    pthread_sigmask(SIG_UNBLOCK, &alarm_only, NULL);
    alarm(LATE_SECONDS);
}

static const char *signal_name(int number) {
    switch (number) {
    case SIGSEGV:
        return "an access to memory that is not there";
    case SIGBUS:
        return "an access to memory that cannot be read";
    case SIGILL:
        return "an instruction that is none";
    case SIGFPE:
        return "a division that cannot be done";
    case SIGABRT:
        return "the program gave up";
    default:
        return "a signal";
    }
}

static void crashed(int number, siginfo_t *info, void *context) {
    static int reported;
    static pthread_t reporter;

    (void)context;
    if (!__atomic_exchange_n(&reported, 1, __ATOMIC_SEQ_CST)) {
        reporter = pthread_self();
        if (page_on) {
            limit_the_report();
        }
        port_log_file_last_words();
        if (number == SIGABRT && words[0] != 0) {
            snprintf(why_now, sizeof(why_now), "%s", words);
            say("[port] crashed: %s\n", why_now);
        } else {
            snprintf(why_now, sizeof(why_now), "signal %d, %s", number, signal_name(number));
            say("[port] crashed: signal %d (%s) at %p\n", number, signal_name(number), info->si_addr);
        }
        if (port_crash_note()[0] != 0) {
            say("[port] on a thread which was %s\n", port_crash_note());
        }
#ifdef __GLIBC__
        {
            void *callers[48];
            int count = backtrace(callers, 48);

            if (stderr_has_room()) {
                backtrace_symbols_fd(callers, count, STDERR_FILENO);
            }
        }
#endif
        port_crash_page(why_now);
    } else if (pthread_equal(reporter, pthread_self())) {
        start_page(why_now); /* (the report itself crashed) */
    } else { /* another thread is at it, and ends the program: not before it is done */
        struct timespec left = {.tv_sec = LATE_SECONDS + 5};

        while (nanosleep(&left, &left) != 0) {
        }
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
    port_crash_exceptions();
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

static void say(const char *format, ...) {
    char line[1024];
    va_list args;
    int length;

    va_start(args, format);
    length = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (length > 0) {
        write_stderr(line, length < (int)sizeof(line) ? length : (int)sizeof(line) - 1);
    }
}
