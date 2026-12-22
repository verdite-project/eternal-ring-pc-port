/* Copies of the game on one data folder (port/include/port/copies.h): number N holds a lock on <folder>/running-N.lock,
   an empty file that stays. The lock is on the file, not in it, so nothing is left to clear up after a crash. */
#include "port/copies.h"

#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include "port/data_dir.h"
#include "port/file_replace.h"

#define PATH_BYTES 1024
#define MOST_COPIES 100

/* 1 when the lock is ours (kept until the program ends), 0 when another has it, -1 when there can be none here */
static int take(const char *path) {
#ifdef _WIN32
    OVERLAPPED at = {0};
    /* (shared, so that a virus scanner that looks at it is not taken for a copy of the game) */
    HANDLE file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD error;

    if (file == INVALID_HANDLE_VALUE) {
        return -1;
    }
    if (LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at)) {
        return 1;
    }
    error = GetLastError();
    CloseHandle(file);
    return error == ERROR_LOCK_VIOLATION || error == ERROR_IO_PENDING ? 0 : -1;
#else
    int file = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    int busy;

    if (file < 0) {
        return -1;
    }
    if (flock(file, LOCK_EX | LOCK_NB) == 0) {
        return 1;
    }
    busy = errno == EWOULDBLOCK;
    close(file);
    return busy ? 0 : -1;
#endif
}

static int own_number;

int port_copies_number(void) {
    return own_number;
}

int port_copies_start(const char *folder, int played) {
    int first = played ? 0 : 1;
    int number = first;

    if (!data_dir_make_folders(folder)) {
        return first;
    }
    for (; number < MOST_COPIES; number++) {
        char path[PATH_BYTES];
        int n = snprintf(path, sizeof(path), "%s/running-%d.lock", folder, number);
        int taken = n > 0 && (size_t)n < sizeof(path) ? take(path) : -1;

        if (taken < 0) {
            number = first; /* (a folder where nothing can be written, or without locks: as if alone) */
            break;
        }
        if (taken > 0) {
            break;
        }
    }
    own_number = number;
    port_temp_number(number);
    return number;
}
