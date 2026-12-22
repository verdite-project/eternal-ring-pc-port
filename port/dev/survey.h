/* The stage's floors and light as its data has them (port/dev/survey.c). */
#ifndef PORT_DEV_SURVEY_H
#define PORT_DEV_SURVEY_H

struct ModelInstance;

typedef struct {
    int found;
    float height;
    int kind;        /* what it does: 1 and 2 kill */
    int model, prop; /* the model's number among the stage's, or among the props */
    int off;         /* the model's collision is switched off */
} DevFloor;

/* The floor that feet at that place would land on, as the game's search finds it */
DevFloor dev_floor_under(float x, float feet, float z, int with_off);
/* The same for many places: gathered once, with what the area's culling switched off, then asked. Walls: 0 none within
   the radius of a player whose feet are there, 1 a prop's (a door, perhaps), 2 the stage's. */
void dev_floors_gather(void);
DevFloor dev_gathered_floor(float x, float feet, float z);
int dev_gathered_walls(float x, float feet, float z, float radius);
int dev_gathered_wall_between(const float *eye, const float *feet);
/* The middle of the model's collision shape; its place when it has none. */
void dev_model_middle(struct ModelInstance *model, float *middle);
/* --route's file, and its part of each frame (port/dev/route.c) */
void dev_route_load(const char *path);
void dev_route_frame(void);
/* Logs the stage's light, fog and kinds of floor, and the floor under each entrance. */
void dev_survey(void);

#endif
