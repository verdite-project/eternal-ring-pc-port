/* Card import (port/include/port/card_import.h), after Holyland's port/platform/card_import.c.

   The card image. Pages of 512 bytes, each followed by 16 bytes of ECC in most images (which are not read); two pages to a
   1 KB cluster. The superblock (page 0) gives the number of clusters (0x30), the first cluster of the area that files are in
   (0x34), the root directory's cluster in that area (0x3C) and the indirect FAT clusters (0x50, 32 of them): each of those
   holds 256 numbers of FAT clusters, each FAT cluster 256 entries, one for each cluster of the area: bit 31 set when it is in
   use, the file's next cluster in bits 0 to 30. A block that has gone bad is not in any file's chain. A directory is a file
   of 512-byte entries: mode (0x8000 in use, 0x20 a directory, 0x10 a file), the length (a file's bytes, a directory's
   entries), at 0x10 the first cluster, at 0x40 the name. */
#include "port/card_import.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif

#include "port/file_replace.h"

#define PAGE_BYTES 512u
#define ECC_BYTES 16u
#define CLUSTER_BYTES 1024u
#define ENTRY_BYTES 512u
#define IN_USE 0x8000u
#define IS_FOLDER 0x0020u
#define IS_FILE 0x0010u
#define CLUSTERS_MOST 0x20000u /* 128 MB: twice the largest card there is */
#define IMAGE_MOST (CLUSTERS_MOST * 2u * (PAGE_BYTES + ECC_BYTES))

#define GAME "BISLUS-20015" /* then the line's two digits */
#define ICON_MOST 0x40000u
#define TITLE_AT 0xC0u /* icon.sys: the title, 68 bytes of Shift JIS */
#define TITLE_BYTES 68u
/* in the game's title: the line's digit, the level's two, and behind its end the place's number (port/game/save_data.c) */
#define TITLE_LINE 0x1F
#define TITLE_TENS 0x27
#define TITLE_ONES 0x29
#define TITLE_AREA 0x3F
#define TITLE_ZERO 0x4F /* the second byte of a wide 0 */

#define PATH_BYTES 4096

/* ---- Files of the host ---- */

/* A whole file of at most `most` bytes (malloc'd, with room for one more), or NULL */
static uint8_t *read_whole(const char *path, size_t most, size_t *size) {
    struct stat info;
    uint8_t *bytes = NULL;
    FILE *file;

    if (stat(path, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 || (unsigned long long)info.st_size > most ||
        (file = fopen(path, "rb")) == NULL) {
        return NULL;
    }
    *size = (size_t)info.st_size;
    bytes = malloc(*size + 1);
    if (bytes != NULL && fread(bytes, 1, *size, file) != *size) {
        free(bytes);
        bytes = NULL;
    }
    fclose(file);
    return bytes;
}

static int is_there(const char *path) {
    struct stat info;

    return stat(path, &info) == 0;
}

static int is_folder(const char *path) {
    struct stat info;

    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

/* `a`/`b`; 0 when it does not fit */
static int join(char *out, const char *a, const char *b) {
    const int n = snprintf(out, PATH_BYTES, "%s/%s", a, b);

    return n > 0 && n < PATH_BYTES;
}

/* ---- A card image ---- */

typedef struct {
    const uint8_t *image;
    size_t page;       /* from one page to the next: 512, or 528 */
    uint32_t clusters; /* whole ones in the image */
    uint32_t area;     /* the first that files are in */
    uint32_t root;
} Image;

typedef struct {
    uint32_t mode, length, cluster;
    char name[33];
} Entry;

static uint32_t get16(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t get32(const uint8_t *p) {
    return get16(p) | get16(p + 2) << 16;
}

/* A page of a cluster, or NULL when that is past the image's end */
static const uint8_t *page_of(const Image *c, uint32_t cluster, uint32_t page) {
    return cluster < c->clusters ? c->image + ((size_t)cluster * 2 + page) * c->page : NULL;
}

/* A cluster's word; 0 when it cannot be read */
static int word_of(const Image *c, uint32_t cluster, uint32_t index, uint32_t *word) {
    const uint8_t *page = page_of(c, cluster, index / 128);

    if (page == NULL) {
        return 0;
    }
    *word = get32(page + index % 128 * 4);
    return 1;
}

/* The cluster after `n`, both of the area; 0 when `n` is not in use, or that cannot be read */
static int next_of(const Image *c, uint32_t n, uint32_t *next) {
    uint32_t at = n / 256, table, entry;

    if (at / 256 >= 32 || !word_of(c, 0, 0x50 / 4 + at / 256, &table) || !word_of(c, table, at % 256, &table) ||
        !word_of(c, table, n % 256, &entry) || !(entry & 0x80000000u)) {
        return 0;
    }
    *next = entry & 0x7FFFFFFFu;
    return 1;
}

/* The first `length` bytes of the file that begins at cluster `n` (malloc'd), or NULL when there are not as many */
static uint8_t *read_chain(const Image *c, uint32_t n, uint32_t length) {
    const uint32_t count = length / CLUSTER_BYTES + (length % CLUSTER_BYTES != 0);
    uint8_t *out;

    if (count > c->clusters - c->area || (out = malloc((size_t)count * CLUSTER_BYTES + 1)) == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < count; i++) {
        for (uint32_t p = 0; p < 2; p++) {
            const uint8_t *page = n < c->clusters - c->area ? page_of(c, c->area + n, p) : NULL;

            if (page == NULL) {
                free(out);
                return NULL;
            }
            memcpy(out + (size_t)i * CLUSTER_BYTES + p * PAGE_BYTES, page, PAGE_BYTES);
        }
        if (!next_of(c, n, &n)) {
            free(out);
            return NULL;
        }
    }
    return out;
}

static void read_entry(const uint8_t *p, Entry *entry) {
    entry->mode = get16(p);
    entry->length = get32(p + 4);
    entry->cluster = get32(p + 0x10);
    memcpy(entry->name, p + 0x40, 32);
    entry->name[32] = '\0';
}

/* A directory's entries, one after the other (malloc'd), or NULL */
static uint8_t *read_folder(const Image *c, const Entry *folder) {
    return folder->length <= c->clusters * (CLUSTER_BYTES / ENTRY_BYTES)
               ? read_chain(c, folder->cluster, folder->length * ENTRY_BYTES)
               : NULL;
}

/* With pages this far apart, is there a root directory where the superblock says? */
static int open_with(Image *c, const uint8_t *image, size_t size, size_t page, Entry *root) {
    const uint8_t *first;

    memset(c, 0, sizeof(*c));
    c->image = image;
    c->page = page;
    c->clusters = (uint32_t)(size / (page * 2));
    c->area = get32(image + 0x34);
    c->root = get32(image + 0x3C);
    if (c->area >= c->clusters || c->root >= c->clusters - c->area) {
        return 0;
    }
    first = page_of(c, c->area + c->root, 0);
    read_entry(first, root); /* its own entry "." has its length, but not where it is */
    root->cluster = c->root;
    return (root->mode & (IN_USE | IS_FOLDER)) == (IN_USE | IS_FOLDER) && strcmp(root->name, ".") == 0;
}

/* ---- A save, from an image or a folder card ---- */

typedef struct {
    const Image *image; /* and the save's folder on it, */
    const Entry *folder;
    const char *path; /* or the folder of the host */
} Source;

static uint8_t *read_file(const Source *from, const char *name, size_t most, size_t *size) {
    uint8_t *entries, *out = NULL;

    if (from->image == NULL) {
        char path[PATH_BYTES];

        return join(path, from->path, name) ? read_whole(path, most, size) : NULL;
    }
    entries = read_folder(from->image, from->folder);
    for (uint32_t i = 0; entries != NULL && i < from->folder->length; i++) {
        Entry entry;

        read_entry(entries + (size_t)i * ENTRY_BYTES, &entry);
        if ((entry.mode & (IN_USE | IS_FILE)) == (IN_USE | IS_FILE) && strcmp(entry.name, name) == 0) {
            if (entry.length <= most) {
                *size = entry.length;
                out = read_chain(from->image, entry.cluster, entry.length);
            }
            break;
        }
    }
    free(entries);
    return out;
}

/* A file of `least` to `most` bytes into `out`; how many, or 0 when it is not there or of another size */
static size_t read_into(const Source *from, const char *name, uint8_t *out, size_t least, size_t most) {
    size_t size = 0;
    uint8_t *file = read_file(from, name, most, &size);

    size = file != NULL && size >= least ? size : 0;
    if (size > 0) {
        memcpy(out, file, size);
    }
    free(file);
    return size;
}

static size_t read_title(const Source *from, uint8_t *out) {
    return read_into(from, "icon.sys", out, TITLE_AT + TITLE_BYTES, PORT_CARD_TITLE_MOST);
}

/* The save's line, 0 to 7, when a folder of that name is this game's; else -1 */
static int line_of(const char *name) {
    const size_t n = sizeof(GAME) - 1;

    return strncmp(name, GAME, n) == 0 && name[n] == '0' && name[n + 1] >= '0' && name[n + 1] < '0' + PORT_CARD_SAVES &&
                   name[n + 2] == '\0'
               ? name[n + 1] - '0'
               : -1;
}

/* A title's Shift JIS as plain letters; 0 when there is more in it than Latin letters, digits and a few signs */
static int plain_title(const uint8_t *title, char *out) {
    size_t n = 0;

    for (size_t i = 0; i < TITLE_BYTES && title[i] != 0; i++) {
        const uint32_t c = title[i];
        uint32_t wide;

        if (c >= 0x20 && c < 0x7F) {
            out[n++] = (char)c;
            continue;
        }
        if (++i >= TITLE_BYTES) {
            return 0;
        }
        wide = c << 8 | title[i];
        out[n++] = (char)(wide == 0x8140                       ? ' '
                          : wide == 0x8146                     ? ':'
                          : wide == 0x8144                     ? '.'
                          : wide == 0x817C                     ? '-'
                          : wide >= 0x824F && wide <= 0x8258   ? '0' + (int)(wide - 0x824F)
                          : wide >= 0x8260 && wide <= 0x8279   ? 'A' + (int)(wide - 0x8260)
                          : wide >= 0x8281 && wide <= 0x829A   ? 'a' + (int)(wide - 0x8281)
                                                               : 0);
        if (out[n - 1] == 0) {
            return 0;
        }
    }
    while (n > 0 && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
    return n > 0;
}

/* A save that is not this game's: its title, when it can be written here, and its folder */
static void add_other(const Source *from, const char *name, PortCardSaves *saves) {
    char title[TITLE_BYTES + 1], clean[33];
    uint8_t icon_sys[PORT_CARD_TITLE_MOST];
    size_t n = 0;

    if (saves->others++ >= PORT_CARD_OTHERS) {
        return;
    }
    for (; n < sizeof(clean) - 1 && name[n] != '\0'; n++) {
        clean[n] = (char)(name[n] >= 0x20 && name[n] < 0x7F ? name[n] : '?');
    }
    clean[n] = '\0';
    if (read_title(from, icon_sys) > 0 && plain_title(icon_sys + TITLE_AT, title)) {
        snprintf(saves->other_names[saves->others - 1], PORT_CARD_NAME_BYTES, "%.50s (%s)", title, clean);
    } else {
        snprintf(saves->other_names[saves->others - 1], PORT_CARD_NAME_BYTES, "%s", clean);
    }
}

static void add_save(const Source *from, const char *name, PortCardCheck check, PortCardSaves *saves) {
    const int line = line_of(name);
    PortCardSave *save;
    size_t size = 0;

    for (int i = 0; i < saves->count; i++) {
        if (saves->saves[i].number == line) { /* (only a damaged card has two of a name) */
            return;
        }
    }
    save = &saves->saves[saves->count++]; /* (so there are never more than lines) */
    save->number = line;
    save->title_bytes = (uint32_t)read_title(from, save->title);
    save->whole = save->title_bytes > 0 && read_into(from, name, save->data, sizeof(save->data), sizeof(save->data)) > 0 &&
                  check(save->data, save->title);
    if (!save->whole) {
        return;
    }
    save->level = (save->title[TITLE_AT + TITLE_TENS] - TITLE_ZERO) * 10 + save->title[TITLE_AT + TITLE_ONES] - TITLE_ZERO;
    save->area = save->title[TITLE_AT + TITLE_AREA];
    save->icon = read_file(from, "ETERNAL.ICO", ICON_MOST, &size);
    save->icon_bytes = save->icon != NULL ? (uint32_t)size : 0;
}

static void add(const Source *from, const char *name, PortCardCheck check, PortCardSaves *saves) {
    if (line_of(name) >= 0) {
        add_save(from, name, check, saves);
    } else {
        add_other(from, name, saves);
    }
}

static int by_line(const void *a, const void *b) {
    return ((const PortCardSave *)a)->number - ((const PortCardSave *)b)->number;
}

/* ---- The whole card ---- */

PortCardResult port_card_read_image(const uint8_t *image, size_t size, PortCardCheck check, PortCardSaves *saves) {
    static const char mark[] = "Sony PS2 Memory Card Format ";
    Image card;
    Entry root;
    uint8_t *entries;

    memset(saves, 0, sizeof(*saves));
    if (size < PAGE_BYTES || memcmp(image, mark, sizeof(mark) - 1) != 0 || get16(image + 0x28) != PAGE_BYTES ||
        get16(image + 0x2A) != 2) {
        return PORT_CARD_NOT_CARD;
    }
    /* (not by the file's size: a file that is cut short is still read as far as it goes) */
    if (size > IMAGE_MOST || (!open_with(&card, image, size, PAGE_BYTES + ECC_BYTES, &root) &&
                              !open_with(&card, image, size, PAGE_BYTES, &root)) ||
        (entries = read_folder(&card, &root)) == NULL) {
        return PORT_CARD_DAMAGED;
    }
    for (uint32_t i = 0; i < root.length; i++) {
        Entry entry;
        const Source from = {&card, &entry, NULL};

        read_entry(entries + (size_t)i * ENTRY_BYTES, &entry);
        if ((entry.mode & (IN_USE | IS_FOLDER)) == (IN_USE | IS_FOLDER) && entry.name[0] != '\0' &&
            strcmp(entry.name, ".") != 0 && strcmp(entry.name, "..") != 0) {
            add(&from, entry.name, check, saves);
        }
    }
    free(entries);
    qsort(saves->saves, (size_t)saves->count, sizeof(saves->saves[0]), by_line);
    return PORT_CARD_OK;
}

/* A PCSX2 folder card has a file _pcsx2_superblock; a folder with a save of the game's in it does as well */
static PortCardResult read_folder_card(const char *path, PortCardCheck check, PortCardSaves *saves) {
    char at[PATH_BYTES];
    const struct dirent *item;
    int card = join(at, path, "_pcsx2_superblock") && is_there(at);
    DIR *folder = opendir(path);

    if (folder == NULL) {
        return PORT_CARD_UNREADABLE;
    }
    while ((item = readdir(folder)) != NULL) {
        const Source from = {NULL, NULL, at};

        if (item->d_name[0] != '.' && item->d_name[0] != '_' && join(at, path, item->d_name) && is_folder(at)) {
            card |= line_of(item->d_name) >= 0;
            add(&from, item->d_name, check, saves);
        }
    }
    closedir(folder);
    qsort(saves->saves, (size_t)saves->count, sizeof(saves->saves[0]), by_line);
    return card ? PORT_CARD_OK : PORT_CARD_NOT_CARD;
}

PortCardResult port_card_read(const char *path, PortCardCheck check, PortCardSaves *saves) {
    PortCardResult result;
    uint8_t *image;
    size_t size = 0;
    struct stat info;

    memset(saves, 0, sizeof(*saves));
    if (is_folder(path)) {
        return read_folder_card(path, check, saves);
    }
    if (stat(path, &info) == 0 && (unsigned long long)info.st_size > IMAGE_MOST) { /* (a disc image, say) */
        return PORT_CARD_NOT_CARD;
    }
    image = read_whole(path, IMAGE_MOST, &size);
    if (image == NULL) {
        return PORT_CARD_UNREADABLE;
    }
    result = port_card_read_image(image, size, check, saves);
    free(image);
    return result;
}

void port_card_free(PortCardSaves *saves) {
    for (int i = 0; i < saves->count; i++) {
        free(saves->saves[i].icon);
    }
    memset(saves, 0, sizeof(*saves));
}

const char *port_card_problem(PortCardResult result) {
    return result == PORT_CARD_UNREADABLE ? "It cannot be read."
           : result == PORT_CARD_NOT_CARD ? "Not a PS2 memory card, or one that was never formatted."
           : result == PORT_CARD_DAMAGED  ? "This memory card is damaged: its list of saves cannot be read."
                                          : "";
}

/* ---- Onto the port's card ---- */

static int line_path(char *out, const char *card, int line) {
    char name[sizeof(GAME) + 2];

    snprintf(name, sizeof(name), GAME "%02d", line);
    return join(out, card, name);
}

int port_card_held_in(const char *card, const PortCardSave *save) {
    for (int line = 0; line < PORT_CARD_SAVES; line++) {
        char folder[PATH_BYTES], path[PATH_BYTES], name[sizeof(GAME) + 2];
        size_t size = 0;
        uint8_t *data;
        int same;

        snprintf(name, sizeof(name), GAME "%02d", line);
        data = line_path(folder, card, line) && join(path, folder, name) ? read_whole(path, PORT_CARD_DATA_BYTES, &size) : NULL;
        same = data != NULL && size == PORT_CARD_DATA_BYTES && memcmp(data, save->data, size) == 0;
        free(data);
        if (same) {
            return line;
        }
    }
    return -1;
}

int port_card_free_line(const char *card) {
    for (int line = 0; line < PORT_CARD_SAVES; line++) {
        char path[PATH_BYTES];

        if (line_path(path, card, line) && !is_there(path)) {
            return line;
        }
    }
    return -1;
}

static int make_folder(const char *path) {
#ifdef _WIN32
    return _mkdir(path) == 0 || errno == EEXIST;
#else
    return mkdir(path, 0777) == 0 || errno == EEXIST;
#endif
}

/* `name` in `folder`, whole and on the disk itself; 0 when not */
static int write_file(const char *folder, const char *name, const uint8_t *bytes, size_t size) {
    char path[PATH_BYTES], temp[PATH_BYTES];
    FILE *file;
    int good;

    if (!join(path, folder, name) || !port_temp_name(temp, sizeof(temp), path, ".new") || (file = fopen(temp, "wb")) == NULL) {
        return 0;
    }
    good = fwrite(bytes, 1, size, file) == size;
    good = fclose(file) == 0 && good && port_replace_file(temp, path);
    if (!good) {
        remove(temp);
    }
    return good;
}

/* The folder that is being made and what may be in it; also one that a run which was stopped left there */
static void drop(const char *folder) {
    char path[PATH_BYTES];

    if (join(path, folder, "icon.sys")) {
        remove(path);
    }
    if (join(path, folder, "ETERNAL.ICO")) {
        remove(path);
    }
    for (int line = 0; line < PORT_CARD_SAVES; line++) {
        if (line_path(path, folder, line)) {
            remove(path);
        }
    }
#ifdef _WIN32
    _rmdir(folder);
#else
    rmdir(folder);
#endif
}

/* The finished folder at its place, where there is none. On Windows a virus scanner may have a new file open for some
   milliseconds. */
static int put_in_place(const char *from, const char *to) {
    for (int tries = 0; tries < 20 && !is_there(to); tries++) {
        if (rename(from, to) == 0) {
            return 1;
        }
#ifdef _WIN32
        Sleep(50);
#else
        nanosleep(&(struct timespec){0, 50000000}, NULL);
#endif
    }
    return 0;
}

int port_card_import(const char *card, const PortCardSave *save) {
    const int line = port_card_free_line(card);
    char made[PATH_BYTES], place[PATH_BYTES], base[PATH_BYTES], name[sizeof(GAME) + 2];
    uint8_t title[PORT_CARD_TITLE_MOST];

    if (!save->whole || line < 0 || !line_path(place, card, line) || !join(base, card, "import") ||
        !port_temp_name(made, sizeof(made), base, ".new")) { /* (a name that the game does not take for a save) */
        return -1;
    }
    snprintf(name, sizeof(name), GAME "%02d", line);
    memcpy(title, save->title, sizeof(title));
    title[TITLE_AT + TITLE_LINE] = (uint8_t)(TITLE_ZERO + 1 + line);
    drop(made);
    if (make_folder(made) && write_file(made, "icon.sys", title, save->title_bytes) &&
        (save->icon == NULL || write_file(made, "ETERNAL.ICO", save->icon, save->icon_bytes)) &&
        write_file(made, name, save->data, sizeof(save->data)) && put_in_place(made, place)) {
        return line;
    }
    drop(made);
    return -1;
}
