/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* A file put in place of another in one step (port/include/port/file_replace.h). */
#ifdef _WIN32
#include <stdio.h>
#include <windows.h>
#else
#define _GNU_SOURCE /* (fsync under -std=c99) */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#endif

#include "port/file_replace.h"

static int copy_number;

void port_temp_number(int number) {
    copy_number = number;
}

int port_temp_name(char *out, size_t size, const char *path, const char *suffix) {
    int n = copy_number == 0 ? snprintf(out, size, "%s%s", path, suffix)
                             : snprintf(out, size, "%s%s%d", path, suffix, copy_number + 1);

    return n > 0 && (size_t)n < size;
}

#ifdef _WIN32
/* another program has one of the files open for a moment (a virus scanner, a cloud folder's sync) */
static int held_open(DWORD error) {
    return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED || error == ERROR_LOCK_VIOLATION;
}

/* The new file's bytes on the disk before its name is: after a power cut an empty file would stand for the old one */
static void flush(const char *temp) {
    HANDLE file = CreateFileA(temp, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file != INVALID_HANDLE_VALUE) {
        (void)FlushFileBuffers(file);
        CloseHandle(file);
    }
}

int port_replace_file(const char *temp, const char *path) {
    DWORD waited_ms = 0;
    DWORD pause_ms = 10;

    flush(temp);
    for (;;) {
        if (MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return 1;
        }
        if (!held_open(GetLastError()) || waited_ms >= FILE_REPLACE_WAIT_MS) {
            return 0;
        }
        Sleep(pause_ms);
        waited_ms += pause_ms;
        if (pause_ms < 200) {
            pause_ms *= 2;
        }
    }
}
#else
static void flush(const char *path, int flags) {
    int file = open(path, flags | O_CLOEXEC);

    if (file >= 0) {
        (void)fsync(file);
        close(file);
    }
}

/* The new file's bytes on the disk before its name is: after a power cut an empty file would stand for the old one.
   Then the folder, which holds the name. */
int port_replace_file(const char *temp, const char *path) {
    const char *slash = strrchr(path, '/');
    char folder[4096] = ".";

    flush(temp, O_WRONLY);
    if (rename(temp, path) != 0) {
        return 0;
    }
    if (slash != NULL && (size_t)(slash - path) + 2 <= sizeof(folder)) {
        memcpy(folder, path, (size_t)(slash - path) + 1);
        folder[slash - path + 1] = 0;
    }
    flush(folder, O_RDONLY | O_DIRECTORY);
    return 1;
}
#endif
