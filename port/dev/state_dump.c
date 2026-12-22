/* --dump-state FILE (developers): the game's whole memory at the end of a run, for tools/state_diff.py to compare with
   another run's of the same program: game RAM, the scratchpad, and the program's own data, where the game's globals are
   (the program is loaded at the same place every time). */
#ifndef _WIN32
#define _GNU_SOURCE /* dl_iterate_phdr */
#endif
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <link.h>
#endif

#include "port/dev_options.h"
#include "port/host.h"
#include "port/platform.h"

/* A piece: its address and size, 8 bytes each, then its bytes */
static void put(FILE *f, uint64_t address, const void *bytes, uint64_t size) {
    if (fwrite(&address, 8, 1, f) != 1 || fwrite(&size, 8, 1, f) != 1 || fwrite(bytes, 1, size, f) != size) {
        PORT_FATAL("--dump-state: not written");
    }
}

#ifdef _WIN32
static void put_program(FILE *f) {
    unsigned char *image = (unsigned char *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(image + ((IMAGE_DOS_HEADER *)image)->e_lfanew);
    IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);

    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
        if ((section->Characteristics & IMAGE_SCN_MEM_WRITE) != 0) {
            put(f, (uint64_t)(uintptr_t)(image + section->VirtualAddress), image + section->VirtualAddress,
                section->Misc.VirtualSize);
        }
    }
}
#else
static int put_segments(struct dl_phdr_info *info, size_t size, void *f) {
    (void)size;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        uintptr_t start = info->dlpi_addr + ph->p_vaddr;

        if (ph->p_type == PT_LOAD && (ph->p_flags & PF_W) != 0) {
            put(f, start, (const void *)start, ph->p_memsz);
        }
    }
    return 1; /* (the first is the program itself) */
}

static void put_program(FILE *f) {
    (void)dl_iterate_phdr(put_segments, f);
}
#endif

void port_dev_dump_state(void) {
    FILE *f;

    if (dev_options.dump_state == NULL) {
        return;
    }
    f = fopen(dev_options.dump_state, "wb");
    if (f == NULL) {
        PORT_FATAL("--dump-state: %s cannot be made", dev_options.dump_state);
    }
    put(f, 0, ee_ram, EE_RAM_SIZE);
    put(f, EE_SCRATCHPAD_ADDRESS, ee_scratchpad, sizeof(ee_scratchpad));
    put_program(f);
    if (fclose(f) != 0) {
        PORT_FATAL("--dump-state: not written");
    }
}
