/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* The program's entry: reads the command line, sets up the PS2's stand-ins, and runs the game's main as the EE's main
   thread (port/platform/kernel.c). */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/crash_note.h"
#include "port/console.h"
#include "port/dev_options.h"
#include "port/disc_check.h"
#include "port/disc_page.h"
#include "port/game_data.h"
#include "port/host.h"
#include "port/host_keys.h"
#include "port/input.h"
#include "port/mc_fault.h"
#include "port/log_ring.h"
#include "port/native.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/play_priority.h"
#include "port/play_input.h"
#include "port/quicksave.h"
#include "port/savestate.h"
#include "port/sanitize.h"
#include "port/settings.h"
#include "port/shots.h"
#include "port/sound_iop.h"
#include "port/thread_name.h"
#include "port/ui.h"
#include "port/vblank_list.h"
#include "port/version.h"
#include "port/window.h"

#if PORT_ASAN
/* ASan's defaults for this program (ASAN_OPTIONS overrides them): no fake stacks, which would keep
   locals outside the EE threads' stacks, where they have no EE address (the game sends packets it builds
   on the stack by DMA); no leak check at exit */
const char *__asan_default_options(void) {
    return "detect_stack_use_after_return=0:detect_leaks=0";
}
#endif

PortOptions port_options;

/* (the last lines are kept too: port/include/port/log_ring.h) */
void port_log(const char *fmt, ...) {
    uint32_t mode = port_host_float_begin();
    char line[LOG_RING_LINE_BYTES];
    va_list args;

    fputs("[port] ", stderr);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    log_ring_add(line);
    port_host_float_end(mode);
}

static void usage(FILE *out) {
    fputs(
        "usage: eternal-ring [--disc PATH] [options]\n"
        "  --disc PATH        your Eternal Ring disc (USA, SLUS-20015) as an .iso or .chd; without it the one chosen at\n"
        "                     the first start\n"
        "  --frames N         stop after N vblanks\n"
        "  --fast             do not hold the game to 59.94 vblanks a second\n"
        "  --headless         no window, and no sound device\n"
        "  --no-audio         no sound device\n"
        "  --renderer NAME    native (Vulkan, drawn from the game's own data), soft (the reference), gs (paraLLEl-GS)\n"
        "                     or none; the default is the setting's, native, or soft where Vulkan 1.3 does not start\n"
        "  --gpu NAME         the graphics card that native draws with, by a part of its name\n"
        "  --compare NAME     soft or gs draws too; --dump-frames writes both pictures and says how they\n"
        "                     differ\n"
        "  --as-played        --compare takes the native picture as it is played, not the one with the PS2's own\n"
        "                     sampling, and holds the mean colours of 40x28 cells against each other; writes\n"
        "                     only the pictures where 2% of them differ\n"
        "  --dump-frames DIR  write the pictures as PNG files in DIR (every Nth vblank's with --dump-every N, from\n"
        "                     vblank V with --dump-from V)\n"
        "  --dump-at V,V,...  with --dump-frames: only these vblanks' pictures\n"
        "  --dump-between N   (developers) and N - 1 pictures between it and the frame before (the modern renderer)\n"
        "  --dump-state FILE  (developers) the game's memory at the end of --frames, for tools/state_diff.py\n"
        "  --pictures RATE    (developers) headless: so many pictures a second are drawn between the game's frames, and\n"
        "                     nobody sees them (ER_PICTURES_LOG=FILE: what each showed)\n"
        "  --draw-for-dumps   draw only the frames a dumped picture needs (soft): much faster; what is\n"
        "                     behind an open menu is wrong then\n"
        "  --clock YYYY-MM-DDTHH:MM:SS  the PS2's clock starts there and runs with the game (a run is the same\n"
        "                     every time); the host's time by default\n"
        "  --saves DIR        the memory cards are the folders DIR/mc0 and DIR/mc1 (the data folder's saves/mc0, mc1)\n"
        "  --settings FILE    this run's settings, in place of the data folder's settings.json (docs/SETTINGS.md)\n"
        "  --set NAME=VALUE   a setting for this run alone, e.g. sound.music=50 (repeatable)\n"
        "  --quick-save-at V[:SLOT],...  quick save as soon as the game can from vblank V (slots 0 to 9)\n"
        "  --quick-load [V:]SLOT,...  quick load, the same way; or a quick save's file (docs/QUICK_SAVES.md)\n"
        "  --state-save-at V[:SLOT],...  save the whole state at vblank V (slots 0 to 99; docs/SAVE_STATES.md)\n"
        "  --state-load [V:]SLOT  load a state before the game starts, or at vblank V\n"
        "  --keys V:KEY,...   press the port's own keys: player_menu (F1), game_save (F2), game_load (F4), state_save\n"
        "                     (F5), state_load (F7); or the menu's: menu.down, menu.page.sound...; or\n"
        "                     shot[=NAME] (docs/PLAYER_MENU.md)\n"
        "  --shots DIR        where --keys' shots go: pictures of the window's contents, menu included, in the sizes\n"
        "                     of --shot-sizes WxH,... (1280x720)\n"
        "  --press V:B[+B][:H] hold buttons B from vblank V for H vblanks (6), e.g. 700:circle (repeatable)\n"
        "  --press @FILE      the same from a file, one a line\n"
        "  --window-sizes P:WxH,...  (developers) a hidden window, this large from picture P on\n"
        "  --act V:ACTION[=AMOUNT][:H]  (developers) a play action by its name in settings.json, e.g.\n"
        "                     700:walk_forward=0.5:60 (repeatable); play then goes by the port's controls\n"
        "  --mouse V:DX,DY[:H] (developers) the mouse moved so many pixels over H vblanks (1), in play\n"
        "  --record-gs FILE   (developers) record what the GS is given (from vblank V with --record-from V)\n"
        "  --skip-movies      (developers) every movie ends at once\n"
        "  --card-fault WHAT  (developers) a memory card that is not there (none), says it has little room (free:KB),\n"
        "                     fails after some bytes more (write:BYTES) or when a file is closed (close),\n"
        "                     is another one each time (changed) or not formatted (unformatted)\n"
        "  --trace-kernel     (developers) log thread and semaphore calls\n"
        "  --list-stages      (developers) the stages, and how many entrances each has\n"
        "  --start-stage N[:PLACE]  (developers) a new game in stage N: at entrance PLACE (0) or at X,Y,Z[,YAW[,PITCH]]\n"
        "  --invincible       (developers) health and magic stay full\n"
        "  --route FILE       (developers) press the pad's buttons so as to follow the way in FILE (docs/STAGES.md)\n"
        "  --console          (developers) commands from standard input, in step with the game (docs/STAGES.md)\n"
        "  --float-check      (developers) log float operations the PS2 answers otherwise\n"
        "  --watch            (developers) log what enemies do: their steps, spells and health\n"
        "  --give all         (developers) start with everything; or ID[:COUNT], as the game numbers things (items\n"
        "                     below 200, weapons to 299, rings to 499, then gems)\n"
        "  --do WHEN:WHAT     (developers) at vblank WHEN, or +N: N after play began (docs/STAGES.md; repeatable)\n"
        "  --do @FILE         one a line\n"
        "ER_DATA_DIR names the folder for saves and settings.\n",
        out);
}

/* --clock YYYY-MM-DDTHH:MM:SS (Holyland's parse_clock): exactly that shape, digits where they go */
static int parse_clock(const char *text) {
    static const char shape[] = "0000-00-00T00:00:00";
    static const int at[6] = {0, 5, 8, 11, 14, 17}, digits[6] = {4, 2, 2, 2, 2, 2};
    int *f = port_options.clock_fields;

    if (strlen(text) != sizeof(shape) - 1) {
        return 0;
    }
    for (size_t k = 0; k < sizeof(shape) - 1; k++) {
        if (shape[k] == '0' ? !isdigit((unsigned char)text[k]) : text[k] != shape[k]) {
            return 0;
        }
    }
    for (int k = 0; k < 6; k++) {
        f[k] = 0;
        for (int d = 0; d < digits[k]; d++) {
            f[k] = f[k] * 10 + (text[at[k] + d] - '0');
        }
    }
    if (f[0] < 2000 ||
        f[0] > 2099 || f[1] < 1 || f[1] > 12 || f[2] < 1 || f[2] > 31 || f[3] < 0 || f[3] > 23 || f[4] < 0 ||
        f[4] > 59 || f[5] < 0 || f[5] > 59) {
        return 0;
    }
    port_options.clock_fixed = 1;
    return 1;
}

/* --set's, made once the settings file is read */
#define MOST_SETS 64
static const char *sets[MOST_SETS];
static int set_count;

/* --quick-save-at and --quick-load */
static const char *quick_save_at, *quick_load;

/* --state-save-at and --state-load */
static const char *state_save_at, *state_load;

/* --shots and --shot-sizes */
static const char *shots, *shot_sizes;
static int hidden_window; /* --window-sizes */

static void bad_option(const char *option, const char *wants, const char *got) {
    fprintf(stderr, "%s wants %s, not %s\n", option, wants, got);
    exit(2);
}

static long long number(const char *option, const char *text) {
    char *end;
    long long value = strtoll(text, &end, 10);

    if (end == text || *end != 0 || value < 0) {
        bad_option(option, "a number", text);
    }
    return value;
}

static void parse_options(int argc, char **argv) {
    static const struct {
        const char *name;
        int *flag;
    } flags[] = {
        {"--fast", &port_options.fast},
        {"--headless", &port_options.headless},
        {"--no-audio", &port_options.no_audio},
        {"--trace-kernel", &port_options.trace_kernel},
        {"--as-played", &port_options.as_played},
        {"--draw-for-dumps", &port_options.draw_for_dumps},
        {"--skip-movies", &port_options.skip_movies},
        {"--list-stages", &dev_options.list_stages},
        {"--invincible", &dev_options.invincible},
        {"--float-check", &dev_options.float_check},
        {"--console", &dev_options.console},
        {"--watch", &dev_options.watch},
    };
    static const struct {
        const char *name;
        const char **text;
    } texts[] = {
        {"--disc", &port_options.disc},           {"--renderer", &port_options.renderer},
        {"--gpu", &port_options.gpu},
        {"--compare", &port_options.compare},     {"--dump-frames", &port_options.dump_frames},
        {"--dump-at", &port_options.dump_at},     {"--saves", &port_options.saves},
        {"--settings", &port_options.settings},   {"--quick-save-at", &quick_save_at},
        {"--quick-load", &quick_load},            {"--shots", &shots},
        {"--shot-sizes", &shot_sizes},
        {"--state-save-at", &state_save_at},      {"--state-load", &state_load},
        {"--record-gs", &port_options.record_gs},
        {"--dump-state", &dev_options.dump_state},
    };
    static const struct {
        const char *name;
        long long *value;
    } numbers[] = {
        {"--frames", &port_options.frames},
        {"--dump-every", &port_options.dump_every},
        {"--dump-from", &port_options.dump_from},
        {"--record-from", &port_options.record_from},
        {"--pictures", &port_options.pictures},
        {"--dump-between", &port_options.between},
    };

    port_options.dump_every = 1;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        const char *value;
        int known = 0;

        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            usage(stdout);
            exit(0);
        }
        for (size_t k = 0; k < sizeof(flags) / sizeof(flags[0]); k++) {
            if (strcmp(arg, flags[k].name) == 0) {
                *flags[k].flag = known = 1;
            }
        }
        if (known) {
            continue;
        }
        value = i + 1 < argc ? argv[i + 1] : NULL;
        if (value != NULL) {
            for (size_t k = 0; k < sizeof(texts) / sizeof(texts[0]); k++) {
                if (strcmp(arg, texts[k].name) == 0) {
                    *texts[k].text = value;
                    known = 1;
                }
            }
            for (size_t k = 0; k < sizeof(numbers) / sizeof(numbers[0]); k++) {
                if (strcmp(arg, numbers[k].name) == 0) {
                    *numbers[k].value = number(arg, value);
                    known = 1;
                }
            }
            if (strcmp(arg, "--set") == 0) {
                if (set_count == MOST_SETS) {
                    bad_option(arg, "no more than 64 changes", value);
                }
                sets[set_count++] = value;
                known = 1;
            } else if (strcmp(arg, "--clock") == 0) {
                if (!parse_clock(value)) {
                    bad_option(arg, "YYYY-MM-DDTHH:MM:SS (2000 to 2099)", value);
                }
                known = 1;
            } else if (strcmp(arg, "--start-stage") == 0) {
                if (!dev_option_start_stage(value)) {
                    bad_option(arg, "N[:ENTRANCE] or N:X,Y,Z[,YAW[,PITCH]]", value);
                }
                known = 1;
            } else if (strcmp(arg, "--window-sizes") == 0) {
                if (!port_window_hidden_sizes(value)) {
                    bad_option(arg, "PICTURE:WIDTHxHEIGHT,... (and a build with SDL3)", value);
                }
                hidden_window = 1;
                port_options.no_audio = 1; /* (nobody is there to hear it) */
                known = 1;
            } else if (strcmp(arg, "--act") == 0) {
                if (!port_play_script_add(value)) {
                    bad_option(arg, "VBLANK:ACTION[=AMOUNT][:HOLD]", value);
                }
                known = 1;
            } else if (strcmp(arg, "--mouse") == 0) {
                if (!port_play_script_mouse(value)) {
                    bad_option(arg, "VBLANK:DX,DY[:HOLD]", value);
                }
                known = 1;
            } else if (strcmp(arg, "--card-fault") == 0) {
                if (!port_mc_fault_parse(value)) {
                    bad_option(arg, "none, free:KB, write:BYTES or close", value);
                }
                known = 1;
            } else if (strcmp(arg, "--give") == 0) {
                if (!dev_option_give(value)) {
                    bad_option(arg, "all or ID[:COUNT]", value);
                }
                known = 1;
            } else if (strcmp(arg, "--route") == 0) {
                dev_options.route = value;
                dev_options.active = known = 1;
            } else if (strcmp(arg, "--do") == 0) {
                if (!dev_option_do(value)) {
                    bad_option(arg, "WHEN:WHAT or @FILE (docs/STAGES.md)", value);
                }
                known = 1;
            } else if (strcmp(arg, "--keys") == 0) {
                if (!port_host_keys_script(value)) {
                    bad_option(arg, "VBLANK:KEY,... in order (player_menu, game_save, game_load, ...)", value);
                }
                known = 1;
            } else if (strcmp(arg, "--press") == 0) {
                if (!(value[0] == '@' ? port_input_script_file(value + 1) : port_input_script_add(value))) {
                    bad_option(arg, "VBLANK:BUTTON[+BUTTON...][:HOLD] or @FILE", value);
                }
                known = 1;
            }
        }
        if (!known) {
            fprintf(stderr, "%s: not an option%s\n", arg, value == NULL ? ", or its value is missing" : "");
            usage(stderr);
            exit(2);
        }
        i++; /* (the value) */
    }
    if (port_options.dump_at != NULL && !vblank_list_valid(port_options.dump_at)) {
        bad_option("--dump-at", "V[,V|A-B...]", port_options.dump_at);
    }
}

#ifdef _WIN32
#include <windows.h>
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
    fflush(stderr);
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
#endif

static int read_disc(void *disc, uint32_t lsn, uint32_t sectors, void *buffer) {
    (void)disc;
    return port_disc_read(lsn, sectors, buffer);
}

/* The disc: the command line's, the one kept in the settings, or in a run a person plays the one they choose now */
static void choose_disc(void) {
    static char path[4096];
    char problem[4096 + 256] = "";
    const char *why = port_options.disc != NULL ? port_disc_check(port_options.disc) : NULL;

    if (why != NULL) {
        snprintf(problem, sizeof(problem), "%s: %s", port_options.disc, why);
    }
    if (port_options.disc != NULL && why == NULL) {
        return;
    }
    if (port_run_is_played()) {
        int chosen = port_disc_page(problem, path, sizeof(path));

        if (chosen == 0) {
            exit(0); /* (the page was closed) */
        }
        if (chosen > 0) {
            port_options.disc = path;
            port_setting_choose_text(SETTING_DISC, path);
            return;
        }
    }
    if (why != NULL) {
        PORT_FATAL("%s", problem);
    }
}

/* No window can be opened. A player's game ends: it would run on unseen and unheard. A test's goes on. */
static void run_without_window(void) {
    if (port_run_is_played()) {
        PORT_FATAL("no window can be opened on this system");
    }
    port_log("no window: running headless");
    port_options.headless = 1;
}

int main(int argc, char **argv) {
    const char *bad_set;
    int windowed;

    port_name_thread("eternal-ring"); /* (the game's thread: the frame profiler's lane) */
#ifdef _WIN32
    SetUnhandledExceptionFilter(crash_report);
    AddVectoredExceptionHandler(0, crash_on_fiber); /* (last in line: int_divide.c's comes first) */
#endif
    parse_options(argc, argv);
#ifdef _WIN32
    if (port_options.headless || hidden_window) { /* nobody is there to click a box away */
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    }
#endif
    port_log("Eternal Ring %s%s(%s)%s; data folder %s", port_version, port_version[0] ? " " : "", port_build_rev,
             port_build_optimized ? "" : ", NOT OPTIMIZED: slow, a developer's Debug build", port_data_dir());
    bad_set = port_settings_start(sets, set_count);
    if (bad_set != NULL) {
        bad_option("--set", "NAME=VALUE, a setting and a value it can have (docs/SETTINGS.md)", bad_set);
    }
    if (!port_quick_options(quick_save_at, quick_load)) {
        bad_option("--quick-save-at", "V[:SLOT],... and --quick-load [V:]SLOT|FILE,..., slots 0 to 9, in order", "this");
    }
    if (!port_state_options(state_save_at, state_load)) {
        fputs("--state-save-at wants V[:SLOT],... in order, and --state-load [V:]SLOT (slots 0 to 99)\n", stderr);
        exit(2);
    }
    if (!port_shots_options(shots, shot_sizes)) {
        bad_option("--shot-sizes", "WIDTHxHEIGHT,...", shot_sizes);
    }
    if (port_run_is_played()) {
        port_fatal_says = port_window_say_fatal;
    }
    port_memory_init();
    port_address_init();
    port_int_divide_init();
    (void)port_wall_seconds(); /* (its first call starts the clock: before there is another thread to ask it) */
    choose_disc();
    port_disc_open(port_options.disc);
    if (!port_data_init(read_disc, NULL)) {
        PORT_FATAL("the game's data: %s", port_data_error());
    }
    if (dev_options.list_stages) {
        return port_dev_list_stages();
    }
    port_gs_init();
    port_ui_init(port_run_is_played());
    port_host_keys_start();
    windowed = !port_options.headless;
    if (windowed && !port_window_open(port_native_on) && !(port_native_on && port_settings_chose_renderer())) {
        run_without_window();
    }
    /* (a PC without Vulkan has no window for it either; the software renderer's is another) */
    if (port_native_on && ((!port_options.headless && !port_window_is_open()) || !port_native_open(port_window_handle()))) {
        if (!port_settings_chose_renderer() || !port_gs_has_renderer("soft")) {
            PORT_FATAL("the native renderer did not start (it needs Vulkan 1.3; --renderer soft draws without a GPU)");
        }
        /* (the setting stays: a driver's update may be all it needs) */
        port_notice("%s", port_native_refused());
        port_window_close();
        port_options.renderer = "soft";
        port_settings_renderer_is("soft");
        port_gs_init();
        if (windowed && !port_window_open(0)) {
            run_without_window();
        }
    }
    /* a headless run is silent */
    port_sound_describe = port_dev_describe_sounds;
    if (dev_options.console) {
        port_console_start();
    }
    port_sound_init(!port_options.headless && !port_options.no_audio);
    if (!port_options.headless) {
        port_play_process();
        port_play_thread();
    }
    port_kernel_init();
    return port_kernel_run(er_game_main);
}
