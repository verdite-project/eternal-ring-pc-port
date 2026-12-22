/* The settings and their file (port/platform/settings.c, settings_table.c), in the folder given as the argument. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "port/data_dir.h"
#include "port/platform.h"
#include "port/settings.h"

static int failures;
static char path[1024], bad_path[1040];

#define CHECK(what)                                                                                                    \
    do {                                                                                                               \
        if (!(what)) {                                                                                                 \
            failures++;                                                                                                \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #what);                                                          \
        }                                                                                                              \
    } while (0)

void port_log(const char *format, ...) {
    (void)format;
}

void port_sleep(double seconds) {
    (void)seconds;
}

static void write_text(const char *text) {
    FILE *f = fopen(path, "wb");

    if (f == NULL || fputs(text, f) < 0 || fclose(f) != 0) {
        printf("cannot write %s\n", path);
        exit(1);
    }
}

/* the file's text; "" when there is none */
static const char *read_back(const char *from) {
    static char text[65536];
    FILE *f = fopen(from, "rb");
    size_t got = 0;

    if (f != NULL) {
        got = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
    }
    text[got] = 0;
    return text;
}

static int file_has(const char *what) {
    return strstr(read_back(path), what) != NULL;
}

static void start_over(void) {
    remove(path);
    remove(bad_path);
}

/* every row can be written and read, and its default is a value it can have */
static void test_table(void) {
    for (int i = 0; i < SETTING_COUNT; i++) {
        const PortSettingInfo *info = port_setting_info((PortSetting)i);

        CHECK(info->key != NULL && port_setting_of_key(info->key) == (PortSetting)i);
        if (info->kind == SETTING_IS_TEXT) {
            continue;
        }
        CHECK(port_setting_allows((PortSetting)i, info->standard));
        CHECK(info->kind != SETTING_IS_CHOICE || info->names != NULL);
        CHECK(info->kind != SETTING_IS_NUMBER || (info->least < info->most && info->step > 0));
        CHECK(info->kind != SETTING_IS_NUMBER || !port_setting_allows((PortSetting)i, info->most + 1));
    }
    CHECK(port_setting_of_key("graphics.nonsense") == SETTING_COUNT);
}

/* each value of each setting, written and read back */
static void test_every_value(void) {
    for (int i = 0; i < SETTING_COUNT; i++) {
        const PortSettingInfo *info = port_setting_info((PortSetting)i);

        for (int value = -2; value <= 501; value++) {
            if (!port_setting_allows((PortSetting)i, value)) {
                continue;
            }
            if (info->kind == SETTING_IS_NUMBER && value > info->least + 3 && value < info->most - 3) {
                continue;
            }
            start_over();
            CHECK(port_settings_open(path) == SETTINGS_FILE_NONE);
            port_setting_choose((PortSetting)i, value);
            CHECK(port_settings_flush());
            CHECK(port_settings_open(path) == SETTINGS_FILE_READ);
            CHECK(port_setting((PortSetting)i) == value && port_setting_chosen((PortSetting)i));
        }
    }
}

static void test_only_choices_are_written(void) {
    start_over();
    CHECK(port_settings_open(path) == SETTINGS_FILE_NONE);
    CHECK(port_setting(SETTING_VSYNC) == 1 && !port_setting_chosen(SETTING_VSYNC));
    CHECK(port_settings_flush());
    CHECK(read_back(path)[0] == 0); /* nothing chosen, no file */
    port_setting_choose(SETTING_VOLUME_MUSIC, 40);
    port_setting_choose(SETTING_VOLUME_MUSIC, 400); /* (none of its values) */
    CHECK(port_setting(SETTING_VOLUME_MUSIC) == 40);
    CHECK(port_settings_flush());
    CHECK(file_has("\"music\"") && file_has("40") && !file_has("vsync"));
    port_setting_reset(SETTING_VOLUME_MUSIC);
    CHECK(port_setting(SETTING_VOLUME_MUSIC) == 100 && !port_setting_chosen(SETTING_VOLUME_MUSIC));
    CHECK(port_settings_flush());
    CHECK(!file_has("\"music\""));
    /* another copy of the game has the file: nothing is written any more */
    port_setting_choose(SETTING_VOLUME_MUSIC, 30);
    port_settings_leave_file();
    CHECK(port_settings_flush());
    CHECK(port_setting(SETTING_VOLUME_MUSIC) == 30 && !file_has("\"music\""));
}

static void test_when(void) {
    start_over();
    port_settings_open(path);
    port_setting_choose(SETTING_RENDERER, PORT_RENDERER_SOFT);
    CHECK(port_setting(SETTING_RENDERER) == PORT_RENDERER_NATIVE); /* this run goes on */
    CHECK(port_setting_next(SETTING_RENDERER) == PORT_RENDERER_SOFT);
    port_setting_choose(SETTING_VSYNC, 0);
    CHECK(port_setting(SETTING_VSYNC) == 0);
    port_setting_choose_text(SETTING_DISC, "D:/Games/\xC3\x89ternal \"Ring\"\\disc.iso");
    port_setting_choose_text(SETTING_GPU, "Voodoo 5");
    CHECK(port_setting_text(SETTING_GPU)[0] == 0); /* (from the next start) */
    CHECK(strcmp(port_setting_text_next(SETTING_GPU), "Voodoo 5") == 0);
    CHECK(port_settings_flush());
    port_settings_open(path);
    CHECK(port_setting(SETTING_RENDERER) == PORT_RENDERER_SOFT);
    CHECK(strcmp(port_setting_text(SETTING_GPU), "Voodoo 5") == 0);
    CHECK(strcmp(port_setting_text_next(SETTING_GPU), "Voodoo 5") == 0);
    CHECK(strcmp(port_setting_text(SETTING_DISC), "D:/Games/\xC3\x89ternal \"Ring\"\\disc.iso") == 0);
}

/* what the file has and this version does not know stays, and so does a value it cannot use, until it is changed */
static void test_unknown_stays(void) {
    start_over();
    write_text("{\"later\": {\"deep\": [1, 2.5, \"x\"]}, \"graphics\": {\"vsync\": false, \"rays\": 7, "
               "\"anisotropic_filtering\": \"64x\", \"field_of_view\": 1e9}, \"sound\": 3, \"menu\": null}");
    CHECK(port_settings_open(path) == SETTINGS_FILE_READ);
    CHECK(port_setting(SETTING_VSYNC) == 0);
    CHECK(port_setting(SETTING_ANISOTROPY) == 16 && !port_setting_chosen(SETTING_ANISOTROPY));
    CHECK(port_setting(SETTING_FIELD_OF_VIEW) == PORT_FIELD_OF_VIEW_GAME);
    port_setting_choose(SETTING_VSYNC, 1);
    CHECK(port_settings_flush());
    CHECK(file_has("\"later\"") && file_has("2.5") && file_has("\"rays\"") && file_has("64x"));
    port_setting_choose(SETTING_ANISOTROPY, 8);
    port_setting_choose(SETTING_VOLUME_VOICE, 10); /* its object's name holds a number */
    CHECK(port_settings_flush());
    CHECK(!file_has("64x") && file_has("8x"));
    CHECK(port_settings_open(path) == SETTINGS_FILE_READ);
    CHECK(port_setting(SETTING_VOLUME_VOICE) == 10);
}

static void test_bad_file(void) {
    static const char *const texts[] = {"{\"graphics\": {", "[1, 2]", "{} trailing", "not json", "7"};

    for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
        start_over();
        write_text(texts[i]);
        CHECK(port_settings_open(path) == SETTINGS_FILE_BAD);
        CHECK(strcmp(read_back(bad_path), texts[i]) == 0);
        CHECK(port_settings_take_problem() != NULL && port_settings_take_problem() == NULL);
        port_setting_choose(SETTING_MUTE, 1); /* saving goes on */
        CHECK(port_settings_flush());
        CHECK(port_settings_open(path) == SETTINGS_FILE_READ && port_setting(SETTING_MUTE) == 1);
    }
    /* a second bad file takes the first one's place */
    write_text("again");
    CHECK(port_settings_open(path) == SETTINGS_FILE_BAD && strcmp(read_back(bad_path), "again") == 0);
    /* an empty file holds nothing to keep */
    start_over();
    write_text("");
    CHECK(port_settings_open(path) == SETTINGS_FILE_NONE);
    CHECK(read_back(bad_path)[0] == 0);
}

static void test_written_once_still(void) {
    start_over();
    port_settings_open(path);
    port_setting_choose(SETTING_VOLUME_MASTER, 50);
    port_settings_poll(10.0);
    port_settings_poll(10.4);
    CHECK(read_back(path)[0] == 0);
    port_setting_choose(SETTING_VOLUME_MASTER, 55);
    port_settings_poll(10.45);
    port_settings_poll(10.6);
    CHECK(read_back(path)[0] == 0);
    port_settings_poll(11.0);
    CHECK(file_has("55"));
}

/* the file cannot be written (its folder's name is a file's): said once, tried again later, nothing lost */
static void test_cannot_write(void) {
    char below[1100];

    start_over();
    write_text("{}");
    snprintf(below, sizeof(below), "%s/settings.json", path);
    if (port_settings_open(below) != SETTINGS_FILE_NONE) {
        port_settings_take_problem(); /* (POSIX: "not a directory" is no missing file) */
        return;
    }
    port_setting_choose(SETTING_MUTE, 1);
    port_settings_poll(1.0);
    port_settings_poll(2.0);
    CHECK(port_settings_take_problem() != NULL);
    port_settings_poll(8.0);
    CHECK(port_settings_take_problem() == NULL);
    CHECK(!port_settings_flush());
}

static void test_this_run(void) {
    start_over();
    port_settings_open(path);
    CHECK(port_setting_parse_for_this_run("graphics.vsync=false") && port_setting(SETTING_VSYNC) == 0);
    CHECK(port_setting_parse_for_this_run("graphics.frame_rate=144") && port_setting(SETTING_FRAME_RATE) == 144);
    CHECK(port_setting_parse_for_this_run("graphics.frame_rate=screen"));
    CHECK(port_setting(SETTING_FRAME_RATE) == PORT_FRAME_RATE_SCREEN);
    CHECK(port_setting_parse_for_this_run("graphics.shape=21:9") && port_setting(SETTING_SHAPE) == PORT_SHAPE_21_9);
    CHECK(port_setting_parse_for_this_run("graphics.renderer=soft"));
    CHECK(port_setting(SETTING_RENDERER) == PORT_RENDERER_SOFT);
    CHECK(port_setting_next(SETTING_RENDERER) == PORT_RENDERER_NATIVE);
    CHECK(!port_setting_parse_for_this_run("graphics.vsync"));
    CHECK(!port_setting_parse_for_this_run("graphics.vsync=7"));
    CHECK(!port_setting_parse_for_this_run("graphics.shape=5:4"));
    CHECK(!port_setting_parse_for_this_run("sound.volume=101"));
    CHECK(!port_setting_parse_for_this_run("nothing=1"));
    CHECK(port_settings_flush());
    CHECK(read_back(path)[0] == 0); /* none of it is kept */
}

/* a run that keeps nothing writes nothing */
static void test_no_file(void) {
    start_over();
    port_settings_defaults();
    port_setting_choose(SETTING_VSYNC, 0);
    CHECK(port_setting(SETTING_VSYNC) == 0);
    port_settings_poll(1.0);
    port_settings_poll(9.0);
    CHECK(port_settings_flush());
    CHECK(read_back(path)[0] == 0);
}

static void test_objects(void) {
    cJSON *object = cJSON_CreateObject();

    start_over();
    port_settings_open(path);
    CHECK(port_settings_object("controls") == NULL);
    cJSON_AddNumberToObject(object, "trigger_press", 30);
    port_settings_set_object("controls", object);
    CHECK(port_settings_flush());
    port_settings_open(path);
    CHECK(cJSON_GetObjectItemCaseSensitive(port_settings_object("controls"), "trigger_press") != NULL);
    port_settings_set_object("controls", NULL);
    CHECK(port_settings_object("controls") == NULL);
}

int main(int argc, char **argv) {
    if (argc != 2 || !data_dir_make_folders(argv[1])) {
        printf("usage: settings_test FOLDER\n");
        return 2;
    }
    snprintf(path, sizeof(path), "%s/settings.json", argv[1]);
    snprintf(bad_path, sizeof(bad_path), "%s.bad", path);
    test_table();
    test_every_value();
    test_only_choices_are_written();
    test_when();
    test_unknown_stays();
    test_bad_file();
    test_written_once_still();
    test_cannot_write();
    test_this_run();
    test_no_file();
    test_objects();
    port_settings_defaults();
    start_over();
    printf(failures ? "%d failed\n" : "settings: all passed\n", failures);
    return failures != 0;
}
