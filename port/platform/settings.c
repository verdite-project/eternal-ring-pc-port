/* settings.json and the settings' values (port/include/port/settings.h). The file is kept as the JSON it was read as,
   and a change edits it in place: that is how everything this version does not know stays. After Citadel's and
   Holyland's settings.c. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "port/data_dir.h"
#include "port/file_replace.h"
#include "port/platform.h"
#include "port/settings.h"

#define FILE_MOST_BYTES ((size_t)1024 * 1024)
#define READ_TRIES 10
#define READ_PAUSE_SECONDS 0.1
#define STILL_SECONDS 0.5     /* a change is written once nothing has changed for this long */
#define TRY_AGAIN_SECONDS 5.0 /* after a write that failed */
#define PATH_BYTES 4096

typedef struct {
    int now, next; /* in this run; at the next start */
    int chosen;
} Value;

static Value values[SETTING_COUNT];
static char texts_now[SETTING_COUNT][PORT_SETTING_TEXT_BYTES], texts_next[SETTING_COUNT][PORT_SETTING_TEXT_BYTES];

static struct {
    cJSON *root;           /* the file's object; NULL until something is in it */
    char path[PATH_BYTES]; /* empty: this run keeps nothing */
    int changed;           /* since the last write */
    int changed_again;     /* since the last poll */
    double write_at;
    char problem[PATH_BYTES + 256];
} file;

/* ---- Values ------------------------------------------------------------------------------------------------------- */
void port_settings_defaults(void) {
    cJSON_Delete(file.root);
    memset(&file, 0, sizeof(file));
    memset(texts_now, 0, sizeof(texts_now));
    memset(texts_next, 0, sizeof(texts_next));
    for (int i = 0; i < SETTING_COUNT; i++) {
        values[i].now = values[i].next = port_setting_info((PortSetting)i)->standard;
        values[i].chosen = 0;
    }
}

int port_setting(PortSetting setting) {
    return values[setting].now;
}

int port_setting_next(PortSetting setting) {
    return values[setting].next;
}

const char *port_setting_text(PortSetting setting) {
    return texts_now[setting];
}

const char *port_setting_text_next(PortSetting setting) {
    return texts_next[setting];
}

int port_setting_chosen(PortSetting setting) {
    return values[setting].chosen;
}

/* ---- The JSON ------------------------------------------------------------------------------------------------------ */
static void now_changed(void) {
    file.changed = file.changed_again = 1;
}

/* The object a key is in, and the key's name in it: "graphics.vsync" -> root's "graphics", "vsync". With `make`, an
   object that is not there is made (in place of a value of that name that is none). NULL when there is none. */
static cJSON *object_of(const char *key, const char **name, int make) {
    const char *dot = strchr(key, '.');
    char group[64];
    cJSON *object;

    if (file.root == NULL && make) {
        file.root = cJSON_CreateObject();
    }
    if (dot == NULL || file.root == NULL) {
        *name = key;
        return file.root;
    }
    *name = dot + 1;
    snprintf(group, sizeof(group), "%.*s", (int)(dot - key), key);
    object = cJSON_GetObjectItemCaseSensitive(file.root, group);
    if (cJSON_IsObject(object) || !make) {
        return cJSON_IsObject(object) ? object : NULL;
    }
    if (object != NULL) {
        cJSON_DeleteItemFromObjectCaseSensitive(file.root, group);
    }
    return cJSON_AddObjectToObject(file.root, group);
}

static const cJSON *item_of(const char *key) {
    const char *name;
    cJSON *object = object_of(key, &name, 0);

    return object != NULL ? cJSON_GetObjectItemCaseSensitive(object, name) : NULL;
}

/* The key given that value (taken over); NULL takes the key out */
static void put_item(const char *key, cJSON *item) {
    const char *name;
    cJSON *object = object_of(key, &name, item != NULL);

    if (object != NULL && cJSON_GetObjectItemCaseSensitive(object, name) == NULL) {
        if (item != NULL && !cJSON_AddItemToObject(object, name, item)) {
            cJSON_Delete(item);
        }
    } else if (object != NULL && item != NULL) {
        if (!cJSON_ReplaceItemInObjectCaseSensitive(object, name, item)) {
            cJSON_Delete(item);
        }
    } else if (object != NULL) {
        cJSON_DeleteItemFromObjectCaseSensitive(object, name);
    } else {
        cJSON_Delete(item); /* (no memory for its object) */
    }
    now_changed();
}

static cJSON *item_for(const PortSettingInfo *info, int value) {
    if (info->kind == SETTING_IS_BOOL) {
        return cJSON_CreateBool(value);
    }
    for (const PortSettingName *n = info->names; n != NULL && n->name != NULL; n++) {
        if (n->value == value) {
            return cJSON_CreateString(n->name);
        }
    }
    return cJSON_CreateNumber(value);
}

/* The value an item of the file gives a setting; 0 when it is none of the setting's */
static int value_of(const PortSettingInfo *info, const cJSON *item, int *value) {
    if (info->kind == SETTING_IS_BOOL) {
        *value = cJSON_IsTrue(item);
        return cJSON_IsBool(item);
    }
    if (cJSON_IsString(item)) {
        for (const PortSettingName *n = info->names; n != NULL && n->name != NULL; n++) {
            if (strcmp(n->name, item->valuestring) == 0) {
                *value = n->value;
                return 1;
            }
        }
        return 0;
    }
    if (info->kind != SETTING_IS_NUMBER || !cJSON_IsNumber(item) || !(item->valuedouble >= info->least) ||
        !(item->valuedouble <= info->most) || item->valuedouble != (double)(int)item->valuedouble) {
        return 0;
    }
    *value = (int)item->valuedouble;
    return 1;
}

/* ---- What the player chooses -------------------------------------------------------------------------------------- */
void port_setting_choose(PortSetting setting, int value) {
    const PortSettingInfo *info = port_setting_info(setting);

    if (!port_setting_allows(setting, value) || (values[setting].next == value && values[setting].chosen)) {
        return;
    }
    values[setting].next = value;
    values[setting].chosen = 1;
    if (info->when != SETTING_AT_NEXT_START) {
        values[setting].now = value;
    }
    put_item(info->key, item_for(info, value));
}

void port_setting_choose_text(PortSetting setting, const char *text) {
    const PortSettingInfo *info = port_setting_info(setting);

    if (info == NULL || info->kind != SETTING_IS_TEXT || strlen(text) >= PORT_SETTING_TEXT_BYTES ||
        (values[setting].chosen && strcmp(texts_next[setting], text) == 0)) {
        return;
    }
    memcpy(texts_next[setting], text, strlen(text) + 1);
    values[setting].chosen = 1;
    if (info->when != SETTING_AT_NEXT_START) {
        memcpy(texts_now[setting], text, strlen(text) + 1);
    }
    put_item(info->key, cJSON_CreateString(text));
}

void port_setting_reset(PortSetting setting) {
    const PortSettingInfo *info = port_setting_info(setting);

    if (info == NULL) {
        return;
    }
    values[setting].next = info->standard;
    values[setting].chosen = 0;
    texts_next[setting][0] = 0;
    if (info->when != SETTING_AT_NEXT_START) {
        values[setting].now = info->standard;
        texts_now[setting][0] = 0;
    }
    if (item_of(info->key) != NULL) {
        put_item(info->key, NULL);
    }
}

void port_setting_for_this_run(PortSetting setting, int value) {
    if (port_setting_allows(setting, value)) {
        values[setting].now = value;
        if (port_setting_info(setting)->when != SETTING_AT_NEXT_START) {
            values[setting].next = value; /* (the menu shows what is in use) */
        }
    }
}

int port_setting_parse_for_this_run(const char *assignment) {
    const char *equals = strchr(assignment, '=');
    const PortSettingInfo *info;
    PortSetting setting;
    cJSON *item;
    char key[64];
    int value, taken;

    if (equals == NULL || (size_t)(equals - assignment) >= sizeof(key)) {
        return 0;
    }
    snprintf(key, sizeof(key), "%.*s", (int)(equals - assignment), assignment);
    setting = port_setting_of_key(key);
    info = port_setting_info(setting);
    if (info == NULL) {
        return 0;
    }
    if (info->kind == SETTING_IS_TEXT) {
        if (strlen(equals + 1) >= PORT_SETTING_TEXT_BYTES) {
            return 0;
        }
        memcpy(texts_now[setting], equals + 1, strlen(equals + 1) + 1);
        return 1;
    }
    /* a word is a string without its quotes; anything else as the file has it */
    item = cJSON_ParseWithOpts(equals + 1, NULL, 1);
    if (!cJSON_IsBool(item) && !cJSON_IsNumber(item)) {
        cJSON_Delete(item);
        item = cJSON_CreateString(equals + 1);
    }
    taken = item != NULL && value_of(info, item, &value);
    cJSON_Delete(item);
    if (taken) {
        port_setting_for_this_run(setting, value);
    }
    return taken;
}

const cJSON *port_settings_object(const char *name) {
    const cJSON *item = file.root != NULL ? cJSON_GetObjectItemCaseSensitive(file.root, name) : NULL;

    return cJSON_IsObject(item) ? item : NULL;
}

void port_settings_set_object(const char *name, cJSON *object) {
    put_item(name, object);
}

/* ---- The file ------------------------------------------------------------------------------------------------------ */
static void problem(const char *format, const char *what) {
    snprintf(file.problem, sizeof(file.problem), format, what);
    port_log("settings: %s", file.problem);
}

const char *port_settings_take_problem(void) {
    static char taken[sizeof(file.problem)];

    if (file.problem[0] == 0) {
        return NULL;
    }
    memcpy(taken, file.problem, sizeof(taken));
    file.problem[0] = 0;
    return taken;
}

/* The whole file's text, the caller's to free. NULL: *found says whether there is a file all the same. */
static char *read_text(const char *path, int *found) {
    FILE *f = NULL;
    char *text;
    size_t got;

    *found = 1;
    for (int i = 0; i < READ_TRIES; i++) {
        f = fopen(path, "rb");
        if (f != NULL) {
            break;
        }
        if (errno == ENOENT) {
            *found = 0;
            return NULL;
        }
        port_sleep(READ_PAUSE_SECONDS); /* (another program has it open: a virus scanner, a cloud folder) */
    }
    if (f == NULL) {
        return NULL;
    }
    text = malloc(FILE_MOST_BYTES + 1);
    if (text == NULL) {
        fclose(f);
        return NULL;
    }
    got = fread(text, 1, FILE_MOST_BYTES, f);
    text[got] = 0;
    if (ferror(f)) {
        free(text);
        text = NULL;
    }
    fclose(f);
    return text;
}

/* Takes the values of the file's JSON; a value that is none of its setting's is said and left where it is */
static void take_values(void) {
    for (int i = 0; i < SETTING_COUNT; i++) {
        const PortSettingInfo *info = port_setting_info((PortSetting)i);
        const cJSON *item = item_of(info->key);
        int value;

        if (item == NULL) {
            continue;
        }
        if (info->kind == SETTING_IS_TEXT) {
            if (cJSON_IsString(item) && strlen(item->valuestring) < PORT_SETTING_TEXT_BYTES) {
                memcpy(texts_now[i], item->valuestring, strlen(item->valuestring) + 1);
                memcpy(texts_next[i], item->valuestring, strlen(item->valuestring) + 1);
                values[i].chosen = 1;
                continue;
            }
        } else if (value_of(info, item, &value)) {
            values[i].now = values[i].next = value;
            values[i].chosen = 1;
            continue;
        }
        port_log("settings: %s has a value this version cannot use: the default is used", info->key);
    }
}

PortSettingsFile port_settings_open(const char *path) {
    char bad[PATH_BYTES + 8];
    char *text;
    int found;

    port_settings_defaults();
    if (strlen(path) + 8 >= sizeof(file.path)) {
        problem("The settings cannot be kept: the name of their file is too long (%s)", path);
        return SETTINGS_FILE_LOCKED;
    }
    text = read_text(path, &found);
    if (text == NULL && found) {
        problem("The settings file could not be read, so changes are not saved this time: %s", path);
        return SETTINGS_FILE_LOCKED;
    }
    if (text == NULL || text[0] == 0) {
        free(text);
        memcpy(file.path, path, strlen(path) + 1);
        return SETTINGS_FILE_NONE;
    }
    file.root = cJSON_ParseWithOpts(text, NULL, 1);
    free(text);
    if (cJSON_IsObject(file.root)) {
        memcpy(file.path, path, strlen(path) + 1);
        take_values();
        return SETTINGS_FILE_READ;
    }
    cJSON_Delete(file.root);
    file.root = NULL;
    snprintf(bad, sizeof(bad), "%s.bad", path);
    if (!port_replace_file(path, bad)) {
        problem("The settings file is damaged and could not be moved aside, so changes are not saved this time: %s",
                path);
        return SETTINGS_FILE_LOCKED;
    }
    memcpy(file.path, path, strlen(path) + 1);
    problem("The settings file was damaged: the defaults are used, and the old file is kept as %s", bad);
    return SETTINGS_FILE_BAD;
}

/* `path`'s folder made */
static int make_folder_of(const char *path) {
    char folder[PATH_BYTES];
    size_t length = strlen(path);

    while (length > 0 && path[length - 1] != '/' && path[length - 1] != '\\') {
        length--;
    }
    if (length <= 1) {
        return 1; /* (here, or the root) */
    }
    memcpy(folder, path, length - 1);
    folder[length - 1] = 0;
    return data_dir_make_folders(folder);
}

int port_settings_flush(void) {
    char temporary[PATH_BYTES + 16];
    uint32_t mode;
    char *text;
    FILE *f;
    int ok;

    if (!file.changed || file.path[0] == 0) {
        return 1;
    }
    mode = port_host_float_begin();
    text = file.root != NULL ? cJSON_Print(file.root) : NULL;
    port_host_float_end(mode);
    ok = text != NULL && port_temp_name(temporary, sizeof(temporary), file.path, ".new") && make_folder_of(file.path);
    f = ok ? fopen(temporary, "wb") : NULL;
    ok = f != NULL && fputs(text, f) >= 0 && fputc('\n', f) != EOF;
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    free(text);
    if (f != NULL && (!ok || !port_replace_file(temporary, file.path))) {
        ok = 0;
        remove(temporary);
    }
    file.changed = !ok;
    return ok;
}

void port_settings_leave_file(void) {
    file.path[0] = 0;
}

void port_settings_poll(double now) {
    static int failed;

    if (!file.changed || file.path[0] == 0) {
        return;
    }
    if (file.changed_again) {
        file.changed_again = 0;
        file.write_at = now + STILL_SECONDS;
        return;
    }
    if (now < file.write_at) {
        return;
    }
    if (port_settings_flush()) {
        failed = 0;
        return;
    }
    file.write_at = now + TRY_AGAIN_SECONDS;
    if (!failed) {
        failed = 1;
        problem("The settings could not be saved: %s cannot be written", file.path);
    }
}
