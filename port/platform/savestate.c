/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port, after Holyland's. */
/* Save states (port/include/port/savestate.h, docs/SAVE_STATES.md): what is in one, when it is made, and what the
   player is told. Its file is state_file.c's.

   When. Only at the kernel's vblank, where every thread of the game is in a kernel call, parked on its fiber: the one
   that runs the vblank switches to the host's own fiber, which runs port_state_host. The DMA controller, VIF1, VU1 and
   the sound all run on the game's thread, so nothing else moves meanwhile.

   What. All that the game's run depends on (`parts`). Not what belongs to the host: the window, the sound device, the
   log, the settings, the files of the memory card.

   Why only the same program. The stacks hold return addresses, and the game's memory and globals hold pointers of 64
   bits: into the game's RAM, into the program's data and code, into the stacks. They stay good because game RAM
   (memory.c) and the stacks (fiber.c) are at fixed addresses and the program is linked at one (CMakeLists.txt); and a
   state names its program by a hash of its code. */
#ifndef _WIN32
#define _GNU_SOURCE /* dl_iterate_phdr */
#endif
#include "port/savestate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <link.h>
#include <pthread.h>
#endif

#include "port/data_dir.h"
#include "port/host.h"
#include "port/movie.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/sanitize.h"
#include "port/state_file.h"

/* (with ASan, whole regions hold the poisoned gaps between variables) */
#if PORT_ASAN
#define state_copy port_raw_copy
#else
#define state_copy memcpy
#endif

#define FIRST_ROOM ((size_t)112 << 20) /* game RAM and the game's data, and some more */
#define PATH_BYTES 1100
#define MAX_SAVE_AT 64

/* ---- What a state can be loaded with ------------------------------------------------------------------------------- */
#ifdef _WIN32
static uint64_t program_hash(void) {
    unsigned char *image = (unsigned char *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)image;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(image + dos->e_lfanew);
    IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
    uintptr_t base = (uintptr_t)image;
    uint64_t hash = state_hash(STATE_HASH_START, &base, sizeof(base));

    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
        hash = state_hash(hash, &section->VirtualAddress, sizeof(section->VirtualAddress));
        hash = state_hash(hash, &section->Misc.VirtualSize, sizeof(section->Misc.VirtualSize));
        if (section->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            hash = state_hash(hash, image + section->VirtualAddress, section->Misc.VirtualSize);
        }
    }
    return hash;
}
#else
static int hash_segments(struct dl_phdr_info *info, size_t size, void *data) {
    uint64_t *hash = data;

    (void)size;
    *hash = state_hash(*hash, &info->dlpi_addr, sizeof(info->dlpi_addr));
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];

        *hash = state_hash(*hash, ph, sizeof(*ph));
        if (ph->p_type == PT_LOAD && (ph->p_flags & PF_X) && !(ph->p_flags & PF_W)) {
            *hash = state_hash(*hash, (const void *)(info->dlpi_addr + ph->p_vaddr), ph->p_memsz);
        }
    }
    return 1; /* (the first one listed is the program) */
}

static uint64_t program_hash(void) {
    uint64_t hash = STATE_HASH_START;

    dl_iterate_phdr(hash_segments, &hash);
    return hash;
}
#endif

static const StateOrigin *this_run(void) {
    static StateOrigin origin;
    static int known;

    if (!known) {
        uint8_t sector[2048] = {0};

        origin.build = program_hash();
        (void)port_disc_read(16, 1, sector); /* its volume descriptor */
        origin.disc = state_hash(STATE_HASH_START, sector, sizeof(sector));
        port_gs_state_name(origin.renderer, sizeof(origin.renderer));
        known = 1;
    }
    return &origin;
}

/* ---- What is in one ------------------------------------------------------------------------------------------------ */
/* the program's image of the game's data (state_begin.c) */
extern char port_state_data_begin[], port_state_data_end[], port_state_bss_begin[], port_state_bss_end[];

static size_t span(const char *begin, const char *end) {
    return (uintptr_t)end > (uintptr_t)begin ? (size_t)((uintptr_t)end - (uintptr_t)begin) : 0;
}

static void image_state(PortStateIo *io) {
    port_state_bytes(io, port_state_data_begin, span(port_state_data_begin, port_state_data_end));
    port_state_bytes(io, port_state_bss_begin, span(port_state_bss_begin, port_state_bss_end));
}

static const struct {
    char tag[5];
    void (*state)(PortStateIo *io);
} parts[] = {
    {"MEM ", port_memory_state}, {"IMG ", image_state},     {"FIBR", port_fiber_state},  {"KERN", port_kernel_state},
    {"DMAC", port_dmac_state},   {"VIF1", port_vif1_state}, {"VU1 ", port_vu1_state},    {"GS  ", port_gs_state},
    {"PAD ", port_pad_state},    {"CDVD", port_cdvd_state}, {"SIF ", port_sif_state},    {"FILE", port_sifdev_state},
    {"LIBC", port_libc_state},   {"MC  ", port_mc_state},   {"SND ", port_sound_state},  {"QUIK", port_quick_state},
    {"END ", NULL},
};

typedef struct {
    PortStateIo io;
    uint8_t *data;
    size_t size, room, at; /* (at: loading, the next byte) */
    int no_memory;         /* (saving: it is not whole) */
} Buffer;

/* realloc; for tests, ER_STATE_ROOM=MB is all the memory there is */
static uint8_t *grown(uint8_t *data, size_t room) {
    const char *most = getenv("ER_STATE_ROOM");

    return most != NULL && room > (size_t)strtoul(most, NULL, 10) << 20 ? NULL : realloc(data, room);
}

static void buffer_bytes(PortStateIo *io, void *data, size_t size) {
    Buffer *b = (Buffer *)io;

    if (io->loading) {
        if (size > b->size - b->at) {
            PORT_FATAL("a save state ends early");
        }
        state_copy(data, b->data + b->at, size);
        b->at += size;
        return;
    }
    if (b->no_memory) {
        return;
    }
    if (size > b->room - b->size) {
        size_t room = b->room != 0 ? b->room : FIRST_ROOM;
        uint8_t *data_grown;

        while (size > room - b->size) {
            room *= 2;
        }
        data_grown = grown(b->data, room);
        if (data_grown == NULL) {
            port_log("state: no memory for %zu MB", room >> 20);
            b->no_memory = 1;
            return;
        }
        b->data = data_grown;
        b->room = room;
    }
    state_copy(b->data + b->size, data, size);
    b->size += size;
}

static void all_parts(PortStateIo *io) {
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        char tag[4];

        memcpy(tag, parts[i].tag, sizeof(tag));
        PORT_STATE(io, tag);
        if (memcmp(tag, parts[i].tag, sizeof(tag)) != 0) {
            PORT_FATAL("a save state is out of step at its part %s", parts[i].tag);
        }
        if (parts[i].state != NULL) {
            parts[i].state(io);
        }
    }
}

/* ---- When ---------------------------------------------------------------------------------------------------------- */
/* Why there can be none in this run */
static const char *refused(void) {
    if (!port_memory_fixed() || !port_fiber_fixed()) {
        return "the game's memory is not at its fixed address in this run";
    }
    if (span(port_state_data_begin, port_state_data_end) == 0 || span(port_state_bss_begin, port_state_bss_end) == 0) {
        return "this build was linked in the wrong order";
    }
    return port_gs_state_refused();
}

static const char *busy(void) {
    return port_movie_is_playing() ? "a movie is playing" : port_mc_state_busy();
}

/* ---- Names --------------------------------------------------------------------------------------------------------- */
static int slot_path(char *out, size_t size, int slot) {
    int n = snprintf(out, size, "%s/states/slot%d.erstate", port_data_dir(), slot);

    return n > 0 && (size_t)n < size;
}

static int make_folder(void) {
    char folder[PATH_BYTES];
    int n = snprintf(folder, sizeof(folder), "%s/states", port_data_dir());

    return n > 0 && (size_t)n < sizeof(folder) && data_dir_make_folders(folder);
}

/* "state", or "state 3" (the player has only the one) */
static const char *name_of(int slot) {
    static char name[16];

    if (slot == 0) {
        return "state";
    }
    snprintf(name, sizeof(name), "state %d", slot);
    return name;
}

const char *port_state_check(int slot, int64_t *time) {
    char path[PATH_BYTES];

    *time = 0;
    return slot_path(path, sizeof(path), slot) ? state_file_check(path, this_run(), time) : "there is none";
}

/* ---- Writing ------------------------------------------------------------------------------------------------------- */
/* The game waits only while its state is copied. A thread packs and writes the copy; one at a time. */
static struct {
    int running, threaded;
    int slot;
    char path[PATH_BYTES];
    Buffer buffer; /* (its memory is kept for the next one: fresh memory costs more than the copy) */
    double copy_ms, write_ms;
    int ok;   /* (the thread's) */
    int done; /* (the thread's last word, atomic) */
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
} writer;

static void write_state(void) {
    double start = port_wall_seconds();

    writer.ok = state_file_write(writer.path, this_run(), writer.buffer.data, writer.buffer.size);
    writer.write_ms = (port_wall_seconds() - start) * 1000.0;
    __atomic_store_n(&writer.done, 1, __ATOMIC_RELEASE);
}

#ifdef _WIN32
static unsigned __stdcall writer_main(void *unused) {
    (void)unused;
    write_state();
    return 0;
}
#else
static void *writer_main(void *unused) {
    (void)unused;
    write_state();
    return NULL;
}
#endif

/* Ends the write under way and says how it went; without `wait`, only when it is through */
static void finish_write(int wait) {
    if (!writer.running || (!wait && !__atomic_load_n(&writer.done, __ATOMIC_ACQUIRE))) {
        return;
    }
    if (writer.threaded) {
#ifdef _WIN32
        WaitForSingleObject(writer.thread, INFINITE);
        CloseHandle(writer.thread);
#else
        pthread_join(writer.thread, NULL);
#endif
    }
    writer.running = 0;
    if (writer.ok) {
        port_log("state: %s saved, %zu MB: the game waited %.0f ms, written in %.0f ms", name_of(writer.slot),
                 writer.buffer.size >> 20, writer.copy_ms, writer.write_ms);
        port_notice("S%s saved", name_of(writer.slot) + 1);
    } else {
        port_log("state: cannot write %s", writer.path);
        port_notice("Can't save the %s: the file could not be written", name_of(writer.slot));
    }
}

static void finish_at_exit(void) {
    finish_write(1);
}

static void start_write(void) {
    static int at_exit;

    if (!at_exit && atexit(finish_at_exit) != 0) {
        PORT_FATAL("atexit");
    }
    at_exit = 1;
    writer.running = 1;
    writer.done = 0;
#ifdef _WIN32
    /* (not CreateThread: that name is the game's PS2 kernel's, kernel.c) */
    writer.thread = (HANDLE)_beginthreadex(NULL, 0, writer_main, NULL, 0, NULL);
    writer.threaded = writer.thread != NULL;
#else
    writer.threaded = pthread_create(&writer.thread, NULL, writer_main, NULL) == 0;
#endif
    if (!writer.threaded) {
        write_state();
    }
}

/* ---- Saving and loading, on the host's fiber ----------------------------------------------------------------------- */
/* 1 when it is done or given up; 0 when it has to wait */
static int save(int slot, int *said_waiting) {
    const char *why = refused();
    double start;

    if (why == NULL && busy() != NULL) {
        if (!*said_waiting) {
            port_notice("The %s will be saved once %s", name_of(slot),
                        port_movie_is_playing() ? "the movie ends" : "the game has saved");
        }
        *said_waiting = 1;
        return 0;
    }
    *said_waiting = 0;
    if (why != NULL) {
        port_notice("Can't save the %s: %s", name_of(slot), why);
        return 1;
    }
    finish_write(1);
    if (!make_folder() || !slot_path(writer.path, sizeof(writer.path), slot)) {
        port_notice("Can't save the %s: no folder for it in the data folder", name_of(slot));
        return 1;
    }
    start = port_wall_seconds();
    writer.slot = slot;
    writer.buffer.io.bytes = buffer_bytes;
    writer.buffer.io.loading = 0;
    writer.buffer.size = 0;
    writer.buffer.no_memory = 0;
    (void)this_run(); /* (made here, for the thread) */
    all_parts(&writer.buffer.io);
    if (writer.buffer.no_memory) {
        port_notice("Can't save the %s: there is not enough memory", name_of(slot));
        return 1;
    }
    writer.copy_ms = (port_wall_seconds() - start) * 1000.0;
    start_write();
    return 1;
}

static int load(int slot) {
    char path[PATH_BYTES];
    const char *why = refused();
    double start = port_wall_seconds();
    Buffer buffer = {{buffer_bytes, 1}, NULL, 0, 0, 0, 0};

    if (why == NULL) {
        why = busy();
    }
    finish_write(1); /* (it may be this very file) */
    if (why == NULL) {
        why = slot_path(path, sizeof(path), slot) ? state_file_read(path, this_run(), &buffer.data, &buffer.size)
                                                  : "its path is too long";
    }
    if (why != NULL) {
        port_notice("Can't load the %s: %s", name_of(slot), why);
        return 0;
    }
    /* (the file is whole and of this very program, so from here on nothing can be missing) */
    all_parts(&buffer.io);
    if (buffer.at != buffer.size) {
        PORT_FATAL("a save state has %zu bytes too many", buffer.size - buffer.at);
    }
    free(buffer.data);
    port_log("state: %s loaded, of vblank %llu, in %.0f ms", name_of(slot), (unsigned long long)port_vblank_count(),
             (port_wall_seconds() - start) * 1000.0);
    port_notice("S%s loaded", name_of(slot) + 1);
    return 1;
}

/* ---- Requests ------------------------------------------------------------------------------------------------------ */
typedef struct {
    unsigned long long vblank;
    int slot;
} At;

static enum { NOTHING, SAVE, LOAD } request;
static int request_slot, request_waits;
static At save_at[MAX_SAVE_AT], load_at; /* the command line's, save_at by vblank */
static int save_at_count, save_at_next, save_at_waits, load_at_waits;
static int load_first; /* before the game starts */

void port_state_request_save(int slot) {
    request = SAVE;
    request_slot = slot;
    request_waits = 0;
}

void port_state_request_load(int slot) {
    request = LOAD;
    request_slot = slot;
}

static int save_is_due(void) {
    return save_at_next < save_at_count && save_at[save_at_next].vblank <= port_vblank_count();
}

static int load_is_due(void) {
    return load_at_waits && load_at.vblank <= port_vblank_count();
}

int port_state_wanted(void) {
    return request != NOTHING || writer.running || save_is_due() || load_is_due();
}

void port_state_host(void) {
    finish_write(0);
    if (load_first) {
        load_first = 0;
        if (!load(load_at.slot)) {
            exit(2);
        }
    }
    if (load_is_due()) {
        load_at_waits = 0;
        load(load_at.slot);
    }
    if (request == LOAD) {
        request = NOTHING;
        load(request_slot);
    } else if (request == SAVE && save(request_slot, &request_waits)) {
        request = NOTHING;
    }
    while (save_is_due() && save(save_at[save_at_next].slot, &save_at_waits)) {
        save_at_next++;
    }
}

/* ---- The command line ---------------------------------------------------------------------------------------------- */
static int slot_of(const char *text, const char **end, int *slot) {
    char *after;
    long value = strtol(text, &after, 10);

    *end = after;
    *slot = (int)value;
    return after != text && value >= 0 && value < PORT_STATE_SLOTS;
}

static int read_save_at(const char *text) {
    while (*text != 0) {
        At *at = &save_at[save_at_count];
        char *after;

        if (save_at_count == MAX_SAVE_AT) {
            return 0;
        }
        at->vblank = strtoull(text, &after, 10);
        at->slot = 0;
        if (after == text || (save_at_count > 0 && at->vblank < at[-1].vblank)) {
            return 0;
        }
        text = after;
        if (*text == ':' && !slot_of(text + 1, &text, &at->slot)) {
            return 0;
        }
        if (*text != 0 && *text++ != ',') {
            return 0;
        }
        save_at_count++;
    }
    return 1;
}

int port_state_options(const char *save_list, const char *load_text) {
    if (save_list != NULL && !read_save_at(save_list)) {
        return 0;
    }
    if (load_text != NULL) {
        const char *colon = strchr(load_text, ':'), *end;

        if (colon != NULL) {
            char *after;

            load_at.vblank = strtoull(load_text, &after, 10);
            if (after != colon) {
                return 0;
            }
            load_text = colon + 1;
        }
        load_first = colon == NULL;
        load_at_waits = colon != NULL;
        if (!slot_of(load_text, &end, &load_at.slot) || *end != 0) {
            return 0;
        }
    }
    return 1;
}
