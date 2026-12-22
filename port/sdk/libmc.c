/* From Citadel (github.com/verdite-project/citadel, MIT), the Shadow Tower Abyss port. */
/* libmc for the PC port (sdk/libmc.h): two memory cards, each a folder of host files, <--saves>/mc0 and mc1
   (saves/mc0 and saves/mc1 in the data folder by default), PS2 cards of 8 MB, formatted. Directories on the card are
   folders, files are files, each in the game's own format. A folder that cannot be made is a card that is not there.

   Each call is accepted (returns 0) and done at once; sceMcSync then gives its result, as libmc's asynchronous
   calls do. Results follow libmc's: 0 or more is success (bytes, a descriptor, entries), -1 a card that is new
   since the last sceMcGetInfo, -2 unformatted, -3 no space, -4 no such file or directory (or one already there,
   for sceMcMkdir), -5 a file that is open or not allowed, -7 too many open files, below -10 no card (the game waits for ever on -10 itself).

   A save that fails leaves the one before it as it was. A file opened for writing is written beside its place
   (NAME.new). A save is a folder with several files, of which the one named as the folder is the game's data and is
   written last: the others wait, closed, until that one has closed well, and then all take their places. When a write
   or a close fails, all of them are thrown away, and so is the folder if it was made for them.

   Names come from the game's save code and save data, so each is checked (port/sdk/mc_path.c) before it
   becomes a host path. Game's thread only. */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/statvfs.h>
#include <unistd.h>
#endif

#include "port/file_replace.h"
#include "port/host.h"
#include "port/mc_fault.h"
#include "port/mc_path.h"
#include "port/platform.h"
#include "port/savestate.h"
#include "sdk/libmc.h"

#define MC_OK 0
#define MC_NEW_CARD (-1)
#define MC_NO_FORMAT (-2)
#define MC_NO_SPACE (-3)
#define MC_NOT_FOUND (-4)
#define MC_DENIED (-5)
#define MC_TOO_MANY_OPEN (-7)
#define MC_NO_CARD (-11)

#define MC_OPEN_READ 0x1
#define MC_OPEN_WRITE 0x2
#define MC_OPEN_CREATE 0x200

#define MC_TYPE_PS2 2
#define MC_CARD_KB 8000 /* an empty 8 MB card */
#define MC_MAX_OPEN 16

#define MC_ATTR_FILE 0x8497 /* readable, writable, executable, a file, closed, on a PS2 card */
#define MC_ATTR_DIR 0x8427  /* readable, writable, executable, a directory, on a PS2 card */

#define MC_PORTS 2
static char card_folder[MC_PORTS][MC_PATH_MAX];
static int card_there[MC_PORTS];
static char current_dir[MC_PATH_MAX] = "/";
static int card_seen[MC_PORTS]; /* sceMcGetInfo told the game about the card (later calls do not say "new") */
static int result_ready;  /* a call is done and sceMcSync has not given its result yet */
static int result_value;
static int result_command;

#define MC_NEW_SUFFIX ".new"
#define MC_NEW_ROOM 16 /* the suffix, with the number of a second copy of the game (port_temp_name) */

static struct {
    FILE *file;
    int writing;
    char path[MC_PATH_MAX]; /* (writing) its place; the file open is path.new */
} open_files[MC_MAX_OPEN];

/* files written and closed that wait for their save's last one */
#define MC_MAX_WAITING 8
static char waiting[MC_MAX_WAITING][MC_PATH_MAX];
static int waiting_count;

static int finish(int command, int value) {
    result_command = command;
    result_value = value;
    result_ready = 1;
    return 0;
}

/* mkdir that makes the parents first; 1 when the folder is there */
static int make_folder(const char *path) {
    char partial[MC_PATH_MAX];
    struct stat info;
    size_t length = strlen(path);

    if (length >= sizeof(partial)) {
        return 0;
    }
    memcpy(partial, path, length + 1);
    for (size_t i = 1; i <= length; i++) {
        if (partial[i] == '/' || partial[i] == '\0') {
            char kept = partial[i];
            int made;

            partial[i] = '\0';
#ifdef _WIN32
            made = _mkdir(partial);
#else
            made = mkdir(partial, 0777);
#endif
            /* a parent that cannot be made may be there all the same (a drive, "E:"): the last one tells */
            if (made != 0 && errno != EEXIST && kept == '\0') {
                return 0;
            }
            partial[i] = kept;
        }
    }
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode); /* (not a file of that name) */
}

static int card_present(int port, int slot) {
    return port >= 0 && port < MC_PORTS && slot == 0 && card_there[port] && !port_mc_fault.no_card;
}

/* the host path of a name on the card; 0 (and logs) if the name cannot be one */
static int host_path_of(int port, const char *name, char *card_path, char *host_path) {
    /* (room for the suffix of a file being written) */
    if (!mc_card_path(current_dir, name, card_path, MC_PATH_MAX) ||
        !mc_host_path(card_folder[port], card_path, host_path, MC_PATH_MAX - MC_NEW_ROOM)) {
        port_log("memory card: a name refused: %.64s", name);
        return 0;
    }
    return 1;
}

static void drop_unfinished(void);

const char *port_card_folder(int port) {
    static char folder[MC_PATH_MAX];
    const int n = port_options.saves != NULL ? snprintf(folder, sizeof(folder), "%s/mc%d", port_options.saves, port)
                                             : snprintf(folder, sizeof(folder), "%s/saves/mc%d", port_data_dir(), port);

    return port >= 0 && port < MC_PORTS && n > 0 && n < MC_PATH_MAX && make_folder(folder) ? folder : NULL;
}

int sceMcInit(void) {
    static int at_exit;

    if (!at_exit) {
        if (atexit(drop_unfinished) != 0) {
            PORT_FATAL("atexit");
        }
        at_exit = 1;
    }
    for (int port = 0; port < MC_PORTS; port++) {
        const char *folder = port_card_folder(port);

        card_there[port] = folder != NULL;
        if (folder != NULL) {
            strcpy(card_folder[port], folder);
        } else {
            port_log("memory card %d: its folder cannot be made: no card", port + 1);
        }
    }
    return 0;
}

/* KB free on the card: the disk's, up to what an 8 MB card has */
static int free_kb(int port) {
    unsigned long long bytes;

    if (port_mc_fault.free_kb >= 0) {
        return port_mc_fault.free_kb;
    }
#ifdef _WIN32
    ULARGE_INTEGER to_caller;

    if (!GetDiskFreeSpaceExA(card_folder[port], &to_caller, NULL, NULL)) {
        return MC_CARD_KB; /* (not known: a write will tell) */
    }
    bytes = to_caller.QuadPart;
#else
    struct statvfs info;

    if (statvfs(card_folder[port], &info) != 0) {
        return MC_CARD_KB;
    }
    bytes = (unsigned long long)info.f_bavail * info.f_frsize;
#endif
    return bytes / 1024 > MC_CARD_KB ? MC_CARD_KB : (int)(bytes / 1024);
}

/* ---- A save's files, written beside their places ------------------------------------------------- */
/* (host_path_of left room for the suffix) */
static void new_path_of(const char *path, char out[MC_PATH_MAX]) {
    (void)port_temp_name(out, MC_PATH_MAX, path, MC_NEW_SUFFIX);
}

/* the length of the folder a path is in */
static size_t folder_length(const char *path) {
    return (size_t)(strrchr(path, '/') - path);
}

static int same_folder(const char *a, const char *b) {
    return folder_length(a) == folder_length(b) && strncmp(a, b, folder_length(a)) == 0;
}

/* Whether the file is named as its folder: the save's data, its last file */
static int is_last_of_save(const char *path) {
    size_t length = folder_length(path);
    size_t from = length;

    while (from > 0 && path[from - 1] != '/') {
        from--;
    }
    return strlen(path + length + 1) == length - from && strncmp(path + length + 1, path + from, length - from) == 0;
}

static void forget_waiting(int i) {
    waiting_count--;
    memmove(waiting[i], waiting[i + 1], (size_t)(waiting_count - i) * sizeof(waiting[0]));
}

static void remove_new(const char *path) {
    char temp[MC_PATH_MAX];

    new_path_of(path, temp);
    if (remove(temp) != 0 && errno != ENOENT) {
        port_log("memory card: %s stays: %s", temp, strerror(errno));
    }
}

/* Throws away what was written of the save that `path` is a file of */
static void drop_save(const char *path) {
    char folder[MC_PATH_MAX];

    remove_new(path);
    for (int i = waiting_count - 1; i >= 0; i--) {
        if (same_folder(waiting[i], path)) {
            remove_new(waiting[i]);
            forget_waiting(i);
        }
    }
    snprintf(folder, sizeof(folder), "%.*s", (int)folder_length(path), path);
    /* (only an empty folder can be removed: a save that was there keeps its own) */
#ifdef _WIN32
    (void)_rmdir(folder);
#else
    (void)rmdir(folder);
#endif
    port_log("memory card: a save failed; what was there before is unchanged");
}

static int put_in_place(const char *path) {
    char temp[MC_PATH_MAX];

    new_path_of(path, temp);
    if (!port_replace_file(temp, path)) {
        port_log("memory card: %s could not be replaced", path);
        return 0;
    }
    return 1;
}

/* A file written well and closed: it waits, or with the last one all take their places. 0 when that failed. */
static int keep_written(const char *path) {
    if (!is_last_of_save(path)) {
        if (waiting_count < MC_MAX_WAITING) {
            snprintf(waiting[waiting_count], sizeof(waiting[0]), "%s", path);
            waiting_count++;
            return 1;
        }
        return put_in_place(path);
    }
    /* the data first: a save without its new picture or title is still the new save */
    if (!put_in_place(path)) {
        return 0;
    }
    for (int i = waiting_count - 1; i >= 0; i--) {
        if (same_folder(waiting[i], path)) {
            (void)put_in_place(waiting[i]); /* (the data is saved: said in the log, no more) */
            forget_waiting(i);
        }
    }
    return 1;
}

/* Files that still wait when the game looks at the card anew are of a save it gave up */
static void drop_waiting(void) {
    while (waiting_count > 0) {
        char path[MC_PATH_MAX];

        memcpy(path, waiting[0], sizeof(path));
        drop_save(path);
    }
}

/* the old file's bytes into the new one, for a caller that writes only a part; 0 when they did not all fit */
static int copy_old(const char *path, FILE *to) {
    char block[4096];
    FILE *from = fopen(path, "rb");
    size_t got;
    int good = 1;

    if (from == NULL) {
        return 1; /* there was none */
    }
    while (good && (got = fread(block, 1, sizeof(block), from)) > 0) {
        good = fwrite(block, 1, got, to) == got;
    }
    good = good && !ferror(from);
    fclose(from);
    rewind(to);
    return good;
}

int sceMcEnd(void) {
    return 0;
}

int sceMcChangeThreadPriority(int level) {
    (void)level;
    return 0;
}

int sceMcGetSlotMax(int port) {
    (void)port;
    return 1;
}

int sceMcGetInfo(int port, int slot, int *type, int *free, int *format) {
    if (port >= 0 && port < MC_PORTS && card_folder[port][0] != 0) {
        card_there[port] = make_folder(card_folder[port]); /* (it may have gone, or come, since) */
    }
    if (!card_present(port, slot)) {
        if (type) {
            *type = 0;
        }
        if (free) {
            *free = 0;
        }
        if (format) {
            *format = 0;
        }
        return finish(1, MC_NO_CARD);
    }
    if (type) {
        *type = MC_TYPE_PS2;
    }
    if (free) {
        *free = free_kb(port);
    }
    if (format) {
        *format = !port_mc_fault.unformatted;
    }
    if (port_mc_fault.unformatted) {
        return finish(1, MC_NO_FORMAT);
    }
    if (!card_seen[port] || port_mc_fault.changed) {
        card_seen[port] = 1;
        return finish(1, MC_NEW_CARD);
    }
    return finish(1, MC_OK);
}

int sceMcSync(int mode, int *cmd, int *result) {
    (void)mode;
    if (!result_ready) {
        return -1; /* nothing was running */
    }
    result_ready = 0;
    if (cmd) {
        *cmd = result_command;
    }
    if (result) {
        *result = result_value;
    }
    return 1;
}

int sceMcOpen(int port, int slot, char *name, int mode) {
    char card_path[MC_PATH_MAX], host_path[MC_PATH_MAX], temp[MC_PATH_MAX];
    int writing = (mode & MC_OPEN_WRITE) != 0;
    int there;
    struct stat info;
    int fd;

    if (!card_present(port, slot)) {
        return finish(2, MC_NO_CARD);
    }
    if (!host_path_of(port, name, card_path, host_path) || strcmp(card_path, "/") == 0) {
        return finish(2, MC_NOT_FOUND);
    }
    for (fd = 0; fd < MC_MAX_OPEN && open_files[fd].file != NULL; fd++) {
    }
    if (fd == MC_MAX_OPEN) {
        return finish(2, MC_TOO_MANY_OPEN);
    }
    there = stat(host_path, &info) == 0;
    if ((there && S_ISDIR(info.st_mode)) || (!there && !(writing && (mode & MC_OPEN_CREATE)))) {
        /* (a folder in a file's place: the game waits for ever on "not allowed") */
        return finish(2, MC_NOT_FOUND);
    }
    new_path_of(host_path, temp);
    open_files[fd].file = fopen(writing ? temp : host_path, writing ? "w+b" : "rb");
    if (open_files[fd].file == NULL) {
        port_log("memory card: %s did not open: %s", writing ? temp : host_path, strerror(errno));
        if (writing) {
            drop_save(host_path);
        }
        return finish(2, MC_NOT_FOUND);
    }
    open_files[fd].writing = writing;
    memcpy(open_files[fd].path, host_path, sizeof(host_path));
    if (writing && !copy_old(host_path, open_files[fd].file)) {
        fclose(open_files[fd].file);
        open_files[fd].file = NULL;
        drop_save(host_path);
        return finish(2, MC_NO_SPACE);
    }
    return finish(2, fd);
}

/* (the end of the program) a save not finished leaves nothing behind */
static void drop_unfinished(void) {
    for (int fd = 0; fd < MC_MAX_OPEN; fd++) {
        if (open_files[fd].file != NULL) {
            fclose(open_files[fd].file);
            open_files[fd].file = NULL;
            if (open_files[fd].writing) {
                drop_save(open_files[fd].path);
            }
        }
    }
    drop_waiting();
}

static FILE *file_of(int fd) {
    return fd >= 0 && fd < MC_MAX_OPEN ? open_files[fd].file : NULL;
}

int sceMcClose(int fd) {
    FILE *file = file_of(fd);
    int good;

    if (file == NULL) {
        return finish(3, MC_NOT_FOUND);
    }
    open_files[fd].file = NULL;
    good = fclose(file) == 0; /* (what a full disk refuses may show only here) */
    if (!good) {
        port_log("memory card: a file did not close: %s", strerror(errno));
    }
    if (open_files[fd].writing) {
        if (!good || port_mc_fault.close_fails || !keep_written(open_files[fd].path)) {
            drop_save(open_files[fd].path);
            /* (the game takes no other word for a failed close: it would wait for ever on "no space") */
            return finish(3, MC_NOT_FOUND);
        }
    }
    return finish(3, MC_OK);
}

/* A file that could not be written: closed and thrown away at once, as the game does not close it */
static int write_failed(int fd, int command) {
    port_log("memory card: a write failed");
    fclose(open_files[fd].file);
    open_files[fd].file = NULL;
    drop_save(open_files[fd].path);
    return finish(command, MC_NO_SPACE);
}

int sceMcFlush(int fd) {
    FILE *file = file_of(fd);

    if (file == NULL) {
        return finish(10, MC_NOT_FOUND);
    }
    if (open_files[fd].writing && fflush(file) != 0) {
        return write_failed(fd, 10);
    }
    return finish(10, MC_OK);
}

int sceMcRead(int fd, void *buff, int size) {
    FILE *file = file_of(fd);

    if (file == NULL || size < 0) {
        return finish(5, MC_NOT_FOUND);
    }
    return finish(5, (int)fread(buff, 1, (size_t)size, file));
}

int sceMcWrite(int fd, void *buff, int size) {
    FILE *file = file_of(fd);
    size_t want, written;

    if (file == NULL || size < 0 || !open_files[fd].writing) {
        return finish(6, MC_NOT_FOUND);
    }
    want = (size_t)size;
    if (port_mc_fault.write_bytes >= 0) { /* (a disk that fills up, for the tests) */
        want = want < (size_t)port_mc_fault.write_bytes ? want : (size_t)port_mc_fault.write_bytes;
        port_mc_fault.write_bytes -= (int)want;
    }
    written = fwrite(buff, 1, want, file);
    /* (written out now: the game hears of a full disk while it still can say so) */
    if (written != (size_t)size || fflush(file) != 0) {
        return write_failed(fd, 6); /* (a count of the bytes that did go would be a success to the game) */
    }
    return finish(6, (int)written);
}

int sceMcSeek(int fd, int offset, int mode) {
    FILE *file = file_of(fd);
    static const int whence[3] = {SEEK_SET, SEEK_CUR, SEEK_END};
    long position;

    if (file == NULL || mode < 0 || mode > 2 || fseek(file, offset, whence[mode]) != 0) {
        return finish(4, MC_NOT_FOUND);
    }
    position = ftell(file);
    return finish(4, position < 0 ? MC_NOT_FOUND : (int)position);
}

int sceMcMkdir(int port, int slot, char *name) {
    char card_path[MC_PATH_MAX], host_path[MC_PATH_MAX];
    struct stat info;

    if (!card_present(port, slot)) {
        return finish(11, MC_NO_CARD);
    }
    if (!host_path_of(port, name, card_path, host_path)) {
        return finish(11, MC_NOT_FOUND);
    }
    if (stat(host_path, &info) == 0) {
        return finish(11, MC_NOT_FOUND); /* already there */
    }
    return finish(11, make_folder(host_path) ? MC_OK : MC_NO_SPACE);
}

int sceMcChdir(int port, int slot, char *newDir, char *currentDir) {
    char card_path[MC_PATH_MAX], host_path[MC_PATH_MAX];
    struct stat info;

    if (!card_present(port, slot)) {
        return finish(12, MC_NO_CARD);
    }
    if (currentDir != NULL) {
        /* libmc's callers give a buffer of 1024 bytes (MC_PATH_MAX) */
        snprintf(currentDir, MC_PATH_MAX, "%s", current_dir);
    }
    if (!host_path_of(port, newDir, card_path, host_path) || stat(host_path, &info) != 0 || !S_ISDIR(info.st_mode)) {
        return finish(12, MC_NOT_FOUND);
    }
    snprintf(current_dir, sizeof(current_dir), "%s", card_path);
    return finish(12, MC_OK);
}

static void entry_time(sceMcStDateTime *out, time_t when) {
    struct tm parts;

#ifdef _WIN32
    if (gmtime_s(&parts, &when) != 0) {
#else
    if (gmtime_r(&when, &parts) == NULL) {
#endif
        memset(out, 0, sizeof(*out));
        return;
    }
    out->Resv2 = 0;
    out->Sec = (unsigned char)parts.tm_sec;
    out->Min = (unsigned char)parts.tm_min;
    out->Hour = (unsigned char)parts.tm_hour;
    out->Day = (unsigned char)parts.tm_mday;
    out->Month = (unsigned char)(parts.tm_mon + 1);
    out->Year = (unsigned short)(parts.tm_year + 1900);
}

/* one directory entry for the game; 0 when the name does not fit the card's 32 bytes */
static int fill_entry(sceMcTblGetDir *entry, const char *name, const struct stat *info) {
    size_t length = strlen(name);

    if (length >= sizeof(entry->EntryName)) {
        return 0;
    }
    memset(entry, 0, sizeof(*entry));
    memcpy(entry->EntryName, name, length);
    entry_time(&entry->_Create, info->st_mtime);
    entry_time(&entry->_Modify, info->st_mtime);
    if (S_ISDIR(info->st_mode)) {
        entry->AttrFile = MC_ATTR_DIR;
    } else {
        entry->AttrFile = MC_ATTR_FILE;
        entry->FileSizeByte = info->st_size > 0x7FFFFFFF ? 0x7FFFFFFFu : (unsigned int)info->st_size;
    }
    return 1;
}

/* The entries matching a name whose last part may hold '*' and '?', as libmc's (mode 0: from the first; a
   later call with another mode gives nothing more, as the game asks for all at once) */
int sceMcGetDir(int port, int slot, char *name, int mode, int maxent, sceMcTblGetDir *table) {
    char card_path[MC_PATH_MAX], folder_card[MC_PATH_MAX], folder_host[MC_PATH_MAX], entry_host[MC_PATH_MAX];
    const char *pattern;
    char *slash;
    struct stat info;
    struct dirent *item;
    DIR *dir;
    int count = 0;

    if (!card_present(port, slot)) {
        return finish(13, MC_NO_CARD);
    }
    if (mode != 0 || maxent <= 0) {
        return finish(13, 0);
    }
    drop_waiting();
    if (!mc_card_path(current_dir, name, card_path, sizeof(card_path)) || strcmp(card_path, "/") == 0) {
        return finish(13, MC_NOT_FOUND);
    }
    slash = strrchr(card_path, '/');
    pattern = slash + 1;
    snprintf(folder_card, sizeof(folder_card), "%.*s", (int)(slash - card_path), card_path);
    if (folder_card[0] == '\0') {
        snprintf(folder_card, sizeof(folder_card), "/");
    }
    if (!mc_host_path(card_folder[port], folder_card, folder_host, sizeof(folder_host))) {
        return finish(13, MC_NOT_FOUND);
    }
    dir = opendir(folder_host);
    if (dir == NULL) {
        return finish(13, MC_NOT_FOUND);
    }
    while (count < maxent && (item = readdir(dir)) != NULL) {
        int is_dot = strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0;
        int n;

        /* a card lists "." and ".." in a directory, not at its root */
        if (is_dot && strcmp(folder_card, "/") == 0) {
            continue;
        }
        if (!mc_name_matches(pattern, item->d_name)) {
            continue;
        }
        n = snprintf(entry_host, sizeof(entry_host), "%s/%s", folder_host, item->d_name);
        if (n < 0 || (size_t)n >= sizeof(entry_host) || stat(entry_host, &info) != 0) {
            continue;
        }
        if (fill_entry(&table[count], item->d_name, &info)) {
            count++;
        }
    }
    if (closedir(dir) != 0) {
        port_log("memory card: %s", strerror(errno));
    }
    return finish(13, count);
}

int sceMcDelete(int port, int slot, char *name) {
    char card_path[MC_PATH_MAX], host_path[MC_PATH_MAX];

    if (!card_present(port, slot)) {
        return finish(15, MC_NO_CARD);
    }
    if (!host_path_of(port, name, card_path, host_path) || strcmp(card_path, "/") == 0) {
        return finish(15, MC_NOT_FOUND);
    }
    return finish(15, remove(host_path) == 0 ? MC_OK : MC_NOT_FOUND);
}

int sceMcRename(int port, int slot, char *oldname, char *newname) {
    char old_card[MC_PATH_MAX], old_host[MC_PATH_MAX], new_card[MC_PATH_MAX], new_host[MC_PATH_MAX];

    if (!card_present(port, slot)) {
        return finish(16, MC_NO_CARD);
    }
    if (!host_path_of(port, oldname, old_card, old_host) || !host_path_of(port, newname, new_card, new_host)) {
        return finish(16, MC_NOT_FOUND);
    }
    return finish(16, rename(old_host, new_host) == 0 ? MC_OK : MC_NOT_FOUND);
}

int sceMcSetFileInfo(int port, int slot, char *name, void *info, int valid) {
    (void)name;
    (void)info;
    (void)valid;
    return finish(14, card_present(port, slot) ? MC_OK : MC_NO_CARD);
}

int sceMcGetEntSpace(int port, int slot, char *path) {
    (void)path;
    return finish(17, card_present(port, slot) ? 1024 : MC_NO_CARD);
}

int sceMcFormat(int port, int slot) {
    port_mc_fault.unformatted = 0;
    return finish(9, card_present(port, slot) ? MC_OK : MC_NO_CARD);
}

int sceMcUnformat(int port, int slot) {
    /* never erases the folder: the card stays formatted */
    return finish(18, card_present(port, slot) ? MC_OK : MC_NO_CARD);
}

/* (a save state) a state is not taken with a file open on the card: its host FILE is not the next run's */
const char *port_mc_state_busy(void) {
    for (int i = 0; i < MC_MAX_OPEN; i++) {
        if (open_files[i].file != NULL) {
            return "a file is open on the memory card";
        }
    }
    return waiting_count > 0 ? "the game is saving" : NULL;
}

/* (a save state) the card's calls: the folder the game is in and a result not yet given */
void port_mc_state(PortStateIo *io) {
    PORT_STATE(io, current_dir);
    PORT_STATE(io, card_seen);
    PORT_STATE(io, result_ready);
    PORT_STATE(io, result_value);
    PORT_STATE(io, result_command);
    if (io->loading) {
        sceMcInit(); /* (the cards' folders: the game may not have come to it before this state was loaded) */
    }
}
