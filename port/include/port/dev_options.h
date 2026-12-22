/* The developers' options: start in any stage, give things, do things at a time. For tests; none of it runs unless the
   command line asks. The parsing is port/dev/dev_options.c, what they do to the game port/dev/dev_game.c. */
#ifndef PORT_DEV_OPTIONS_H
#define PORT_DEV_OPTIONS_H

/* --start-stage N[:PLACE]. PLACE is the number of one of the stage's entrances (0, the first, by default: --list-stages
   counts them) or a place of its own, X,Y,Z[,YAW[,PITCH]]. */
typedef struct {
    int stage; /* -1: none given */
    int entrance;
    int has_place; /* place and turn say where, not entrance */
    float place[3];
    float turn[2]; /* pitch, yaw, as the game's camera has them */
} DevStage;

typedef enum {
    DEV_STAGE,  /* stage:N[:PLACE]   go to a stage */
    DEV_HOME,   /* home              back to the stage --start-stage said, when the game has gone to another */
    DEV_CAST,   /* cast:RING         put the ring on and cast it */
    DEV_WEAR,   /* wear:SLOT:RING    put the ring in slot 1 to 5, with the magic to cast it; an action casts it */
    DEV_USE,    /* use:ITEM          use one of the item */
    DEV_GIVE,   /* give:ID[:COUNT]   as the script's: items below 200, weapons to 299, rings to 499, gems above */
    DEV_WEAPON, /* weapon:ID         hold the weapon */
    DEV_SCRIPT, /* script:ID         start one of the stage's event scripts */
    DEV_TOUCH,  /* touch:KIND:I      use prop, actor or item I of the stage, as a press beside it does */
    DEV_GOTO,   /* goto:X,Y,Z[,YAW[,PITCH]] */
    DEV_NEAR,   /* near:KIND:I       stand before prop, actor, item or model I and look at it */
    DEV_KILL,   /* kill[:I]          deal actor I, or every one, more damage than it has health */
    DEV_HURT,   /* hurt:N            take N damage */
    DEV_GAIN,   /* gain:N            gain N experience, and the levels it is worth */
    DEV_PRESS,  /* press:B[+B][:H]   hold buttons, as --press */
    DEV_FLAG,   /* flag:N[:VALUE]    set one of the world's flags, which the scripts read and set (1 by default; -1 only logs it) */
    DEV_LOOK,   /* look:DEGREES      turn there, looking level */
    DEV_SURVEY, /* survey            log the stage's light, fog and floors, and the floor under each entrance */
    DEV_SAVE,   /* save:PLACE        open the save screen, as the save point with that place's name does */
    DEV_ENEMY,  /* enemycast:I:SPELL  actor I casts a spell of the enemies' at the player; without I and SPELL: log which there are */
    DEV_REPORT, /* report            a line in the log: where the player is and how things are */
    DEV_VERBS
} DevVerb;

typedef enum { DEV_PROP, DEV_ACTOR, DEV_ITEM, DEV_MODEL } DevKind;

/* --do WHEN:VERB[:...]. WHEN is a vblank, or +V: V vblanks after play began in the first stage. */
typedef struct {
    long long when;
    int after_start;
    DevVerb verb;
    int number, count;
    DevKind kind;
    DevStage stage; /* (DEV_STAGE, DEV_GOTO) */
    char text[64];  /* (DEV_PRESS) */
    int done;
} DevAction;

#define DEV_MAX_ACTIONS 4096

typedef struct {
    DevStage start;
    int invincible;  /* --invincible: neither dies nor runs out of magic */
    int give_all;    /* --give all */
    int float_check; /* --float-check: port/dev/float_check.c */
    int watch; /* --watch: port/dev/watch.c */
    int list_stages; /* --list-stages */
    int console;     /* --console: port/dev/console.c */
    const char *dump_state; /* --dump-state: port/dev/state_dump.c */
    DevAction actions[DEV_MAX_ACTIONS];
    int action_count;
    const char *route; /* --route FILE: port/dev/route.c */
    int active; /* any of them was given */
} DevOptions;
extern DevOptions dev_options;

/* Each reads one option's value; 0 when it is not understood. */
int dev_option_start_stage(const char *text);
int dev_option_give(const char *text); /* all, or ID[:COUNT] */
int dev_option_do(const char *text);   /* one action, or @FILE: a file with one a line (# starts a comment) */

int dev_option_action(const char *text, DevAction *action); /* WHEN:VERB[:...], read only */

/* Prints the stages of the disc and the entrances into them (after port_data_init). Returns the exit code. */
int port_dev_list_stages(void);
/* Lets the calling thread's float operations trap that the EE answers otherwise; again each frame. */
void port_dev_float_check(void);
/* --watch, each frame of play */
void port_dev_watch(void);
/* What the game knows of its sounds, for a recording (port_sound_describe). */
void port_dev_describe_sounds(void (*line)(const char *text));
/* --dump-state, at the end of the run */
void port_dev_dump_state(void);

#endif
