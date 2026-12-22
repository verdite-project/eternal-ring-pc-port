/* The stage's floors and light as its data has them (port/dev/survey.c). */
#ifndef PORT_DEV_SURVEY_H
#define PORT_DEV_SURVEY_H

typedef struct {
    int found;
    float height;
    int kind;        /* what it does: 1 and 2 kill */
    int model, prop; /* the model's number among the stage's, or among the props */
    int off;         /* the model's collision is switched off */
} DevFloor;

/* The floor that feet at that place would land on, as the game's search finds it */
DevFloor dev_floor_under(float x, float feet, float z, int with_off);
/* Logs the stage's light, fog and kinds of floor, and the floor under each entrance. */
void dev_survey(void);

#endif
