/* The stages of the player's disc and the entrances into them, read from the disc (port/dev/stage_list.c). */
#ifndef PORT_DEV_STAGE_LIST_H
#define PORT_DEV_STAGE_LIST_H

#define DEV_STAGES 100 /* the game's tables have this many */
#define DEV_MAX_ENTRANCES 32
#define DEV_MAX_KINDS 64

/* A place the event scripts send the player to */
typedef struct {
    float place[3], turn[2]; /* turn: pitch, yaw */
    int mode;                /* 1: the memory areas go back to their usual sizes */
    int from;                /* the first stage whose script does it */
} DevEntrance;

typedef struct {
    int there; /* 0: no such stage on the disc */
    int models, props, actors, items, script_words;
    int kind_count, kinds[DEV_MAX_KINDS]; /* the first actor of each kind */
    int entrance_count;
    DevEntrance entrances[DEV_MAX_ENTRANCES];
    unsigned char leads_to[DEV_STAGES]; /* the stages its script sends the player to */
    int leads_to_ending;
} DevStageInfo;

/* All of them (read once); NULL when the disc cannot be read. */
const DevStageInfo *dev_stage_list(void);

#endif
