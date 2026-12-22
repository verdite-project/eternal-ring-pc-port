/* The stage's floors and light as its data has them (port/dev/survey.c). */
#ifndef PORT_DEV_SURVEY_H
#define PORT_DEV_SURVEY_H

struct ModelInstance;

typedef struct {
    int found;
    float height;
    int kind;        /* what it does: 1 kills who falls onto it, 2 kills */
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
/* What port/dev/story.c needs of it: turn to a place (and go there), 1 when it is before the player; walk to x, z by the
   way the search finds; press a button, 0 when the last press was just now. */
int dev_route_steer(const float *target, int go, int look);
int dev_route_in_the_way(const ModelInstance *wanted);
void dev_route_back(void);
void dev_route_aside(int side);
int dev_route_go(float x, float z, float near);
int dev_route_tap(const char *button);
/* A line of the file whose word route.c does not know: 1 done, 0 not yet, -1 not a word of the story's either */
int dev_story_word(const char *word, const char *text, long long began, long long now);
/* As a player does in a fight: eats a herb when health is low; casts the worn ring when it is charged, 1 when it did */
void dev_story_heal(void);
extern int dev_story_safe; /* health is made full again each frame */
extern int dev_story_died; /* the route wanted that; until the next game begins */
int dev_story_cast(void);
/* Puts a ring that casts something in slot 0 to 4, and changes nothing else; 0 when it casts nothing */
int dev_wear_ring(int slot, int ring_id);
/* One of --do's actions, VERB[:...], at once; 0 when it is not understood */
int dev_do_text(const char *text);
/* Logs the stage's light, fog and kinds of floor, and the floor under each entrance. */
void dev_survey(void);

#endif
