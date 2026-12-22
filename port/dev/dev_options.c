/* The developers' options' words (port/include/port/dev_options.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/dev_options.h"

DevOptions dev_options = {.start = {.stage = -1}};

/* a whole number at *text, up to a ':' (which is passed) or the end; 0 if there is none */
static int read_number(const char **text, int *value) {
    char *end;
    long n = strtol(*text, &end, 10);

    if (end == *text || (*end != 0 && *end != ':')) {
        return 0;
    }
    *value = (int)n;
    *text = *end == ':' ? end + 1 : end;
    return 1;
}

/* X,Y,Z[,YAW[,PITCH]] */
static int read_place(const char *text, DevStage *out) {
    float values[5] = {0};
    int count = 0;

    for (;;) {
        char *end;

        if (count == 5) {
            return 0;
        }
        values[count] = strtof(text, &end);
        if (end == text) {
            return 0;
        }
        count++;
        if (*end == 0) {
            break;
        }
        if (*end != ',') {
            return 0;
        }
        text = end + 1;
    }
    if (count < 3) {
        return 0;
    }
    memcpy(out->place, values, sizeof(out->place));
    out->turn[1] = values[3];
    out->turn[0] = values[4];
    out->has_place = 1;
    return 1;
}

static int read_stage(const char *text, DevStage *out) {
    DevStage stage = {.stage = -1};

    if (!read_number(&text, &stage.stage) || stage.stage < 0) {
        return 0;
    }
    if (*text != 0) {
        if (strchr(text, ',') != NULL) {
            if (!read_place(text, &stage)) {
                return 0;
            }
        } else if (!read_number(&text, &stage.entrance) || *text != 0 || stage.entrance < 0) {
            return 0;
        }
    }
    *out = stage;
    return 1;
}

static int read_kind(const char **text, DevKind *kind) {
    static const char *const names[] = {"prop:", "actor:", "item:", "model:"};

    for (int i = 0; i < 4; i++) {
        if (strncmp(*text, names[i], strlen(names[i])) == 0) {
            *kind = (DevKind)i;
            *text += strlen(names[i]);
            return 1;
        }
    }
    return 0;
}

int dev_option_start_stage(const char *text) {
    dev_options.active = 1;
    return read_stage(text, &dev_options.start);
}

static int add_action(const DevAction *action) {
    if (dev_options.action_count == DEV_MAX_ACTIONS) {
        return 0;
    }
    dev_options.actions[dev_options.action_count++] = *action;
    dev_options.active = 1;
    return 1;
}

int dev_option_give(const char *text) {
    DevAction action = {.verb = DEV_GIVE, .after_start = 1, .count = 1};

    if (strcmp(text, "all") == 0) {
        dev_options.give_all = dev_options.active = 1;
        return 1;
    }
    return read_number(&text, &action.number) && (*text == 0 || (read_number(&text, &action.count) && *text == 0)) &&
           add_action(&action);
}

int dev_option_action(const char *text, DevAction *action) {
    static const char *const verbs[DEV_VERBS] = {
        "stage", "home", "cast", "wear", "use", "give", "weapon", "script", "touch", "goto", "near", "kill", "hurt",
        "gain", "press", "flag", "look", "survey", "save", "enemycast", "report",
    };
    char *end;
    size_t length;
    int verb;

    memset(action, 0, sizeof(*action));
    if (*text == '+') {
        action->after_start = 1;
        text++;
    }
    action->when = strtoll(text, &end, 10);
    if (end == text || *end != ':' || action->when < 0) {
        return 0;
    }
    text = end + 1;
    length = strcspn(text, ":");
    for (verb = 0; verb < DEV_VERBS; verb++) {
        if (strlen(verbs[verb]) == length && strncmp(verbs[verb], text, length) == 0) {
            break;
        }
    }
    if (verb == DEV_VERBS) {
        return 0;
    }
    action->verb = (DevVerb)verb;
    text += length;
    if (*text == ':') {
        text++;
    }
    action->count = 1;
    switch (action->verb) {
    case DEV_STAGE:
        return read_stage(text, &action->stage);
    case DEV_GOTO:
        return read_place(text, &action->stage);
    case DEV_GIVE:
    case DEV_FLAG:
        return read_number(&text, &action->number) &&
               (*text == 0 || (read_number(&text, &action->count) && *text == 0));
    case DEV_WEAR:
        return read_number(&text, &action->number) && action->number >= 1 && action->number <= 10 &&
               read_number(&text, &action->count) && *text == 0;
    case DEV_CAST:
    case DEV_USE:
    case DEV_WEAPON:
    case DEV_SCRIPT:
    case DEV_HURT:
    case DEV_LOOK:
    case DEV_GAIN:
    case DEV_SAVE:
        return read_number(&text, &action->number) && *text == 0;
    case DEV_ENEMY:
        action->number = -1;
        return *text == 0 || (read_number(&text, &action->number) && action->number >= 0 &&
                              read_number(&text, &action->count) && action->count >= 0 && *text == 0);
    case DEV_KILL:
        action->number = -1;
        return *text == 0 || (read_number(&text, &action->number) && *text == 0);
    case DEV_TOUCH:
    case DEV_NEAR:
        return read_kind(&text, &action->kind) && read_number(&text, &action->number) && *text == 0;
    case DEV_PRESS:
        /* (its shape is --press's, and its reader has the word when it is due) */
        if (*text == 0 || strlen(text) >= sizeof(action->text)) {
            return 0;
        }
        strcpy(action->text, text);
        return 1;
    case DEV_SURVEY:
    case DEV_HOME:
    case DEV_REPORT:
        return *text == 0;
    case DEV_VERBS:
        break;
    }
    return 0;
}

int dev_option_do(const char *text) {
    DevAction action;
    char line[256];
    FILE *file;

    if (*text != '@') {
        return dev_option_action(text, &action) && add_action(&action);
    }
    file = fopen(text + 1, "r");
    if (file == NULL) {
        return 0;
    }
    while (fgets(line, sizeof(line), file) != NULL) {
        line[strcspn(line, "#\r\n")] = 0;
        for (size_t n = strlen(line); n > 0 && line[n - 1] == ' '; n--) {
            line[n - 1] = 0;
        }
        if (line[0] != 0 && !(dev_option_action(line, &action) && add_action(&action))) {
            fprintf(stderr, "%s: not understood: %s\n", text + 1, line);
            fclose(file);
            return 0;
        }
    }
    fclose(file);
    return 1;
}
