/* A recording of the game's requests (sound_record.h) is what its header says, record by record. All data made up. */
#include <stdio.h>
#include <string.h>

#include "sound_record.h"

static int failures;
static FILE *file;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static void expect(char kind, const void *bytes, size_t size) {
    uint8_t head[5];
    uint8_t data[256];
    uint32_t length;

    check(fread(head, 1, 5, file) == 5 && head[0] == (uint8_t)kind, "a record's kind");
    length = head[1] | (uint32_t)head[2] << 8 | (uint32_t)head[3] << 16 | (uint32_t)head[4] << 24;
    if (length != size || size > sizeof(data)) {
        printf("FAIL: record %c is %u bytes, not %u\n", kind, (unsigned)length, (unsigned)size);
        failures++;
        fseek(file, (long)length, SEEK_CUR);
        return;
    }
    check(fread(data, 1, size, file) == size && memcmp(data, bytes, size) == 0, "a record's bytes");
}

int main(int argc, char **argv) {
    static const int32_t args[6] = {1, -1, 0x1234, 0, 5, 6};
    static const uint8_t send[4] = {1, 2, 3, 4};
    static const uint8_t receive[4] = {9, 8, 7, 6};
    const char *path = argc > 1 ? argv[1] : "record_test.rec";
    uint8_t magic[8];
    uint8_t c;

    sound_record_vblank(1, 1); /* not open: nothing happens */
    check(!sound_record_on(), "off until it is opened");
    check(sound_record_open(path), "opened");
    check(sound_record_on(), "on");
    sound_record_vblank(0x100000002ull, 3);
    sound_record_write(0x51000, "abc", 3);
    sound_record_alloc(0x40, 0x12340);
    sound_record_call(7, 0x1010, send, 4, receive, 4);
    sound_record_sd(8, 0x80E0, args, -2);
    sound_record_text("stage 3");
    sound_record_load();
    sound_record_close();
    check(!sound_record_on(), "off after it is closed");

    file = fopen(path, "rb");
    if (file == NULL) {
        printf("FAIL: no file\n");
        return 1;
    }
    check(fread(magic, 1, 8, file) == 8 && memcmp(magic, "ERSNDRC1", 8) == 0, "the file's first bytes");
    expect('V', "\2\0\0\0\1\0\0\0\3\0\0\0\0\0\0\0", 16);
    expect('W', "\0\x10\5\0abc", 7);
    expect('A', "\x40\0\0\0\x40\x23\1\0", 8);
    expect('C', "\7\0\0\0\0\0\0\0\x10\x10\0\0\4\0\0\0\4\0\0\0\1\2\3\4\x9\x8\7\6", 28);
    expect('S', "\x8\0\0\0\0\0\0\0\xE0\x80\0\0\1\0\0\0\xFF\xFF\xFF\xFF\x34\x12\0\0\0\0\0\0\5\0\0\0\6\0\0\0\xFE\xFF\xFF\xFF", 40);
    expect('T', "stage 3", 7);
    expect('L', "", 0);
    check(fread(&c, 1, 1, file) == 0, "nothing after them");
    fclose(file);
    remove(path);
    printf("record_test: %d failed\n", failures);
    return failures != 0;
}
