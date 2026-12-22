/* What a picture wider than the PS2's or one that sees farther shows, and the game's culling leaves out (port/game/wide_view.c). The game's own
   tests go on as they are, with all they write; what only the wider view shows is drawn beside them, and leaves nothing
   behind in the game's memory. */
#ifndef PORT_WIDE_VIEW_H
#define PORT_WIDE_VIEW_H

struct ModelInstance;

typedef enum {
    WIDE_TEST,             /* ModelCull_Test: pieces of the stage, items */
    WIDE_TEST_PROP,        /* ModelCull_TestWide */
    WIDE_TEST_ACTOR,       /* ModelCull_TestSmall */
    WIDE_TEST_KINDS = 3,
    WIDE_RECEIVER = 0x10,  /* shadows fall on it */
    WIDE_TRANSLUCENT = 0x20
} WideKind;

/* The game's test of that kind, and its answer. When that is "not in view" and the wider view has it in view, the
   model is drawn here. */
int WideView_Cull(struct ModelInstance *model, int kind);
/* Stage_DrawActorShadows, at its end: the shadows of and on what was drawn here since Stage_DrawOpaqueModels began. */
void WideView_DrawShadows(void);
void WideView_BeginStage(void);
/* Far away the game draws a person as stiff pieces with gaps between them. Before that draw: where the farther draw
   distance has the near version still, it is drawn, and the game's own is not seen. After it: WideView_EndNear. */
void WideView_DrawNear(struct ModelInstance *model, int kind);
void WideView_EndNear(void);

#endif
