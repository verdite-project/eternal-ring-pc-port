/* The game's side of the sound without the game (sound_rig.h) */
#include "sound_rig.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define seek64 _fseeki64
#else
#define seek64 fseeko
#endif

#define SECTOR 2048u
#define ARCHIVE_TABLE_SECTORS 16u /* the entries' offsets count from after the table */
#define STREAM_TABLE_ADDRESS 0x330940u

const RigTarget rig_port = {sound_init, sound_call, sound_render};
int rig_messages;

static FILE *iso;
static uint32_t archive_lsn;
static uint32_t archive_table[RIG_ENTRIES][2];
static const RigTarget *target;
static uint8_t iop_ram[SOUND_IOP_RAM_SIZE];

/* ---- The disc ---------------------------------------------------------------------------------------------------- */
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int rig_disc_read(uint32_t lsn, uint32_t sectors, void *buffer) {
    return iso != NULL && seek64(iso, (long long)lsn * SECTOR, SEEK_SET) == 0 &&
           fread(buffer, SECTOR, sectors, iso) == sectors;
}

static int same_name(const uint8_t *record, int length, const char *name, int name_length) {
    int i;

    for (i = 0; i < length && record[i] != ';'; i++) {
        if (i >= name_length || toupper((unsigned char)name[i]) != toupper(record[i])) {
            return 0;
        }
    }
    return i == name_length;
}

int rig_disc_find(const char *name, uint32_t *lsn, uint32_t *size) {
    uint8_t sector[SECTOR];
    const char *colon = strchr(name, ':');
    uint32_t at;
    uint32_t bytes;

    if (colon != NULL) {
        name = colon + 1;
    }
    if (!rig_disc_read(16, 1, sector)) {
        return 0;
    }
    at = rd32(sector + 156 + 2);
    bytes = rd32(sector + 156 + 10);
    for (;;) {
        int length;
        uint32_t done;
        int found = 0;

        while (*name == '\\' || *name == '/') {
            name++;
        }
        length = (int)strcspn(name, "\\/;");
        for (done = 0; done < bytes && !found; done += SECTOR) {
            uint32_t o = 0;

            if (!rig_disc_read(at + done / SECTOR, 1, sector)) {
                return 0;
            }
            while (o + 33 < SECTOR && sector[o] != 0) {
                if (same_name(sector + o + 33, sector[o + 32], name, length)) {
                    at = rd32(sector + o + 2);
                    bytes = rd32(sector + o + 10);
                    found = 1;
                    break;
                }
                o += sector[o];
            }
        }
        if (!found) {
            return 0;
        }
        name += length;
        if (*name != '\\' && *name != '/') {
            *lsn = at;
            *size = bytes;
            return 1;
        }
    }
}

uint8_t *rig_read_file(const char *name, uint32_t *size) {
    uint32_t lsn;
    uint8_t *data;

    *size = 0;
    if (!rig_disc_find(name, &lsn, size)) {
        return NULL;
    }
    data = malloc((*size + SECTOR - 1) / SECTOR * SECTOR);
    if (data == NULL || !rig_disc_read(lsn, (*size + SECTOR - 1) / SECTOR, data)) {
        free(data);
        *size = 0;
        return NULL;
    }
    return data;
}

uint8_t *rig_read_entry(int entry, uint32_t *size) {
    uint32_t sectors = entry >= 0 && entry < RIG_ENTRIES ? archive_table[entry][1] : 0;
    uint8_t *data;

    *size = 0;
    if (sectors == 0 || sectors > 0x10000) {
        return NULL;
    }
    data = malloc((size_t)sectors * SECTOR);
    if (data == NULL || !rig_disc_read(archive_lsn + ARCHIVE_TABLE_SECTORS + archive_table[entry][0], sectors, data)) {
        free(data);
        return NULL;
    }
    *size = sectors * SECTOR;
    return data;
}

int rig_open(const char *iso_path) {
    uint8_t table[ARCHIVE_TABLE_SECTORS * SECTOR];
    uint32_t size;
    int i;

    rig_close();
    rig_messages = 0;
    iso = fopen(iso_path, "rb");
    if (iso == NULL) {
        fprintf(stderr, "cannot open %s\n", iso_path);
        return 0;
    }
    if (!rig_disc_find("ERDATA.BIN", &archive_lsn, &size) || !rig_disc_read(archive_lsn, ARCHIVE_TABLE_SECTORS, table)) {
        fprintf(stderr, "%s has no ERDATA.BIN: not Eternal Ring's disc\n", iso_path);
        rig_close();
        return 0;
    }
    for (i = 0; i < RIG_ENTRIES; i++) {
        archive_table[i][0] = rd32(table + i * 8);
        archive_table[i][1] = rd32(table + i * 8 + 4);
    }
    return 1;
}

void rig_close(void) {
    if (iso != NULL) {
        fclose(iso);
        iso = NULL;
    }
}

/* ---- Sound files --------------------------------------------------------------------------------------------------- */
/* A file starts with a version chunk ("IECSsreV", 16 bytes) and a header chunk: "IECSdaeH" in a bank's header, with the
   header's size and the samples' at 0xC and 0x10 of it, "IECSuqeS" in a sequence, with its size at 0xC. The samples
   follow the header: in a pack (a bank at 0x80) where the word at 0xC says, in a stage's files at the next multiple
   of 64. */
void rig_find_files(const uint8_t *data, uint32_t size, RigFiles *files) {
    uint32_t o;

    memset(files, 0, sizeof(*files));
    for (o = 0; o + 0x40 <= size; o += 16) {
        if (memcmp(data + o, "IECSsreV", 8) != 0) {
            continue;
        }
        if (memcmp(data + o + 16, "IECSdaeH", 8) == 0 && files->bank_count < 4) {
            RigBank *b = &files->banks[files->bank_count];

            b->hd = o;
            b->hd_size = rd32(data + o + 0x1C);
            b->bd_size = rd32(data + o + 0x20);
            b->bd = o == 0x80 ? rd32(data + 0xC) : (o + b->hd_size + 63) / 64 * 64;
            if (b->bd + b->bd_size <= size) {
                files->bank_count++;
            }
        } else if (memcmp(data + o + 16, "IECSuqeS", 8) == 0 && files->sq_count < 8) {
            files->sq[files->sq_count] = o;
            files->sq_size[files->sq_count++] = rd32(data + o + 0x1C);
        }
    }
}

int rig_stream_sector(int row, int column, uint32_t *lsn) {
    static uint8_t *elf;
    static uint32_t elf_size;
    uint32_t file_lsn;
    uint32_t size;
    uint32_t address = STREAM_TABLE_ADDRESS + ((uint32_t)row * RIG_STREAM_COLUMNS + (uint32_t)column) * 4;
    int i;

    if (elf == NULL) {
        elf = rig_read_file("SLUS_200.15", &elf_size);
    }
    if (elf == NULL || row < 0 || column < 0 || column >= RIG_STREAM_COLUMNS ||
        !rig_disc_find("VOICE/VOICEALL.ADX", &file_lsn, &size)) {
        return 0;
    }
    for (i = 0; i < (elf[0x2C] | elf[0x2D] << 8); i++) {
        const uint8_t *ph = elf + rd32(elf + 0x1C) + i * 32;
        uint32_t offset = address - rd32(ph + 8);

        if (rd32(ph) == 1 && address >= rd32(ph + 8) && offset + 4 <= rd32(ph + 16)) {
            *lsn = file_lsn + rd32(elf + rd32(ph + 4) + offset);
            return 1;
        }
    }
    return 0;
}

int rig_stream_list(uint32_t *lsns, int max) {
    uint8_t sector[SECTOR];
    uint32_t lsn;
    uint32_t size;
    uint32_t end;
    int count = 0;

    if (!rig_disc_find("VOICE/VOICEALL.ADX", &lsn, &size)) {
        return 0;
    }
    end = lsn + size / SECTOR;
    while (lsn < end && rig_disc_read(lsn, 1, sector) && memcmp(sector, "SShd", 4) == 0) {
        if (lsns != NULL && count < max) {
            lsns[count] = lsn;
        }
        count++;
        lsn += 1 + (rd32(sector + 0x24) + SECTOR - 1) / SECTOR;
    }
    return count;
}

/* ---- The IOP's heap: first fit from 1 MB, 256-byte blocks -------------------------------------------------------- */
#define HEAP_START 0x100000
#define HEAP_BLOCKS 64
static struct {
    int address;
    int size;
} heap[HEAP_BLOCKS];
static int heap_count;

static int heap_alloc(int size) {
    int at = HEAP_START;
    int i;

    size = (size + 255) & ~255;
    for (i = 0; i < heap_count && heap[i].address - at < size; i++) {
        at = heap[i].address + heap[i].size;
    }
    if (size <= 0 || heap_count == HEAP_BLOCKS || at + size > (int)SOUND_IOP_RAM_SIZE - 256) {
        return 0;
    }
    memmove(&heap[i + 1], &heap[i], sizeof(heap[0]) * (size_t)(heap_count - i));
    heap[i].address = at;
    heap[i].size = size;
    heap_count++;
    return at;
}

static int heap_free(int address) {
    int i;

    for (i = 0; i < heap_count; i++) {
        if (heap[i].address == address) {
            heap_count--;
            memmove(&heap[i], &heap[i + 1], sizeof(heap[0]) * (size_t)(heap_count - i));
            return 0;
        }
    }
    return -1;
}

static void message(const char *line) {
    rig_messages++;
    fprintf(stderr, "[sound] %s\n", line);
}

static const SoundHost host = {iop_ram, rig_disc_find, rig_disc_read, heap_alloc, heap_free, message};

const SoundHost *rig_host(void) {
    return &host;
}

/* ---- The game's calls -------------------------------------------------------------------------------------------- */
static uint32_t command_buffer;
static uint32_t spu_end;
static struct {
    int header;
    uint32_t spu;
} banks[16];
static int sequence_heap[4];

int32_t rig_remote(uint32_t function, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5) {
    int32_t send[16] = {0, a1, a2, a3, a4, a5};
    int32_t reply[4] = {0};

    target->call(function, send, sizeof(send), reply, sizeof(reply));
    return reply[0];
}

void rig_start(const RigTarget *with) {
    /* the reverb Sound_InitAudioSystem asks for: core 1, mode 4 and the clearing of its work area, depths, delay and
       feedback (which that mode does not use), the two levels */
    struct {
        int32_t core, mode;
        int16_t depth_l, depth_r;
        int32_t delay, feedback;
        int16_t level_l, level_r;
        int32_t pad[10];
    } reverb = {1, 4 | 0x100, 0x2700, 0x2700, 0x28, 0x28, 0x2700, 0x2700, {0}};
    int32_t reply[4];

    target = with;
    memset(iop_ram, 0, sizeof(iop_ram));
    memset(banks, 0, sizeof(banks));
    memset(sequence_heap, 0, sizeof(sequence_heap));
    heap_count = 0;
    spu_end = 0x5010;
    target->init(&host);
    command_buffer = (uint32_t)rig_remote(0x10, 0, 0, 0, 0, 0);
    rig_remote(0x30, 0x3FFF, 0x3FFF, 0, 0, 0);
    rig_remote(0xA0, 0, 0, 0, 0, 0);
    rig_remote(0x100, 0xA, 0x800, 0, 0, 0);
    target->call(0x40070, &reverb, 0x40, reply, sizeof(reply));
    rig_remote(0x40, 0, 0, 0, 0, 0);
}

int rig_load_bank(int port, const uint8_t *hd, uint32_t hd_size, const uint8_t *bd, uint32_t bd_size) {
    int stereo;
    int mono;
    int samples;
    int failed;

    hd_size = (hd_size + 15) & ~15u;
    bd_size = (bd_size + 15) & ~15u;
    stereo = heap_alloc((int)hd_size);
    mono = heap_alloc((int)hd_size);
    samples = heap_alloc((int)bd_size);
    if (stereo == 0 || mono == 0 || samples == 0 || port < 0 || port > 15) {
        return -1;
    }
    memcpy(iop_ram + stereo, hd, hd_size);
    rig_remote(0x1070, mono, stereo, (int32_t)hd_size, 0, 0);
    memcpy(iop_ram + samples, bd, bd_size);
    failed = rig_remote(0x1010, port, (int32_t)spu_end, stereo, 0, 0);
    if (rig_remote(0x90, 0, 0, samples, (int32_t)spu_end, (int32_t)bd_size) != (int32_t)bd_size) {
        failed = 1;
    }
    rig_remote(0x80, 0, 1, 0, 0, 0);
    heap_free(samples);
    banks[port].header = stereo;
    banks[port].spu = spu_end;
    spu_end += bd_size;
    return failed ? -1 : 0;
}

int rig_load_sequence(int slot, const uint8_t *sq, uint32_t size) {
    size = (size + 15) & ~15u;
    if (sequence_heap[slot & 3] != 0) {
        heap_free(sequence_heap[slot & 3]);
    }
    sequence_heap[slot & 3] = heap_alloc((int)size);
    if (sequence_heap[slot & 3] == 0) {
        return -1;
    }
    memcpy(iop_ram + sequence_heap[slot & 3], sq, size);
    if (rig_remote(0x1010, slot, (int32_t)banks[RIG_PORT_BGM].spu, banks[RIG_PORT_BGM].header, 0, 0) != 0 ||
        rig_remote(0x2000, slot, sequence_heap[slot & 3], 0, 0, 0) != 0) {
        return -1;
    }
    return 0;
}

void rig_play_sequence(int slot, int volume) {
    rig_remote(0x1060, slot, volume, 0, 0, 0);
    rig_remote(0x2030, slot, 1, 0, 0, 0);
    rig_remote(0x1060, slot, volume, 0, 0, 0);
}

int rig_sequence_playing(int slot) {
    return rig_remote(0x2010, slot, 0, 0, 0, 0);
}

static void send_messages(int port, const uint8_t *bytes, int count) {
    int32_t length = count + 3;
    uint8_t *out = iop_ram + command_buffer;

    memcpy(out, &length, 4);
    out[4] = 0xFF;
    out[5] = (uint8_t)port;
    out[6] = (uint8_t)count;
    memcpy(out + 7, bytes, (size_t)count);
    rig_remote(0x1080, 0, 0, 0, 0, 0);
}

void rig_note_on(int port, int key, int program, int note, int volume, int bend, int pan) {
    uint8_t m[] = {0xC0, (uint8_t)program,
                   0xF9, 1, 0, (uint8_t)pan, 0,
                   0xF9, 2, 0, (uint8_t)(bend & 0x7F), (uint8_t)(((bend >> 7) + 64) & 0x7F),
                   0xF9, 0, 0, (uint8_t)volume, 0,
                   0xFD, 0x10, 0, (uint8_t)note, (uint8_t)key, 0x7F, 0};

    send_messages(port, m, sizeof(m));
}

void rig_note_off(int port, int key, int note) {
    uint8_t m[] = {0xFD, 0x10, 0, (uint8_t)note, (uint8_t)key, 0, 0};

    send_messages(port, m, sizeof(m));
}

void rig_note_control(int port, int key, int note, int kind, int value) {
    uint8_t m[] = {0xFD, (uint8_t)kind, 0, (uint8_t)note, (uint8_t)key, (uint8_t)value, 0};

    if (kind == 2) {
        m[5] = (uint8_t)(value & 0x7F);
        m[6] = (uint8_t)(((value >> 7) + 64) & 0x7F);
    }
    send_messages(port, m, sizeof(m));
}

int rig_start_stream(uint32_t lsn) {
    int polls;

    if (rig_remote(0x30C0, 1, (int32_t)lsn, 0x10000, 0, 0) != 0) {
        return -1;
    }
    for (polls = 0; rig_remote(0x30B0, 0, 0, 0, 0, 0) == 0; polls++) {
        if (polls > 100) {
            return -1;
        }
    }
    return rig_remote(0x3020, 1, 0, 0, 0, 0);
}

void rig_stop_stream(void) {
    rig_remote(0x3050, 1, 0, 0, 0, 0);
    rig_remote(0x3030, 1, 0, 0, 0, 0);
}

void rig_render(int16_t *out, int frames) {
    target->render(out, frames);
}

/* ---- Files and measures ------------------------------------------------------------------------------------------ */
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int rig_write_wav(const char *path, const int16_t *frames, uint32_t count) {
    uint8_t header[44] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\0\0\0\0\0\0\0\0\x04\0\x10\0data";
    FILE *f = fopen(path, "wb");
    int ok;

    if (f == NULL) {
        fprintf(stderr, "cannot write %s\n", path);
        return 0;
    }
    put32(header + 4, 36 + count * 4);
    put32(header + 24, SOUND_RATE);
    put32(header + 28, SOUND_RATE * 4);
    put32(header + 40, count * 4);
    ok = fwrite(header, 1, 44, f) == 44 && fwrite(frames, 4, count, f) == count;
    return fclose(f) == 0 && ok;
}

void rig_measure(const int16_t *frames, uint32_t count, RigLevels *levels) {
    double sum[2] = {0, 0};
    double squares = 0;
    uint32_t i;
    int c;

    memset(levels, 0, sizeof(*levels));
    for (i = 0; i < count; i++) {
        for (c = 0; c < 2; c++) {
            int s = frames[i * 2 + (uint32_t)c];

            sum[c] += s;
            squares += (double)s * s;
            if (abs(s) > levels->peak) {
                levels->peak = abs(s);
            }
            if (s == 32767 || s == -32768) {
                levels->clipped++;
            }
            if (i != 0 && abs(s - frames[i * 2 - 2 + (uint32_t)c]) > levels->max_step) {
                levels->max_step = abs(s - frames[i * 2 - 2 + (uint32_t)c]);
            }
        }
    }
    if (count != 0) {
        levels->rms = sqrt(squares / (2.0 * count));
        sum[0] /= count;
        sum[1] /= count;
        levels->dc = fabs(sum[0]) > fabs(sum[1]) ? sum[0] : sum[1];
    }
}

uint32_t rig_crc(uint32_t crc, const void *data, size_t size) {
    const uint8_t *p = data;
    int bit;

    crc = ~crc;
    while (size-- > 0) {
        crc ^= *p++;
        for (bit = 0; bit < 8; bit++) {
            crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1)));
        }
    }
    return ~crc;
}
