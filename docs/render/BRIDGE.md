# From the game's draw functions to the renderer

`port/include/port/native_draw.h` is what the game's patched functions call; `port/game_render/` turns it into
`port/render/render.h`. The calls take the game's own numbers (GS registers, 1/16 pixels, `sceVu0FMATRIX`, its model
data as it lies in memory) and none of its types. They return at once when the native renderer is off.

A patched function says its draw and, unless the packets are wanted too (`--compare`), leaves before it makes any:

```c
    native_sprite(...);
    if (PORT_NATIVE_ONLY) {
        return;
    }
```

What depends on the game's structs (`ModelInstance`, `Bone`) is in `src/game/gfx/native_models.c`, a file the patches add,
so that the model functions' patches are one call each. Particles of a kind share one model: `particle_draw.c` says
whose draw it is (`NativeModel_SetOwner`), so that a particle can be found again in the next frame.

## Which says what

| the game's function | the bridge's | |
| --- | --- | --- |
| `Display_SwapBuffers`, `Display_SwapMainBuffer` | `native_frame_end`, `native_frame_begin` | TEST and half line from the draw environment; the clear colour of context 2 where both clear (`Display_SwapBuffers`): it is the one that stays |
| `Vram_BackupFrame` | `native_frame_backup` | block 0x1180 is the kept frame from then on |
| `Vram_RestoreFrame` | `native_frame_restore` | the kept frame over all of this one |
| `GsState_SetAlpha`, `_SetTest`, `_SetFogColor`, `_SetStageDefaults`, `_SetBlackFogDefaults` | `native_alpha`, `native_test`, `native_fog_colour` | context 1 is 1, anything else 2 |
| `sceGsExecLoadImage`, `sceGsExecStoreImage` | `native_upload`, `native_download` | all textures, glyphs, scrolls |
| `GsVram_CopyRect`, `_CopyRectReverse` | `native_copy` | |
| any model's draw, when `world_view_matrix` has changed | `native_camera` | from its two parts, `D_001FF180` and `D_001FF100` |
| the same, before `sceGsSyncV` | `native_frame_done` | the frame is done: pictures need not wait for the vblank |
| `load_stage` in `main.c` | `native_camera_cut` | teleports inside a stage are seen by how far things went |
| `GsVram_ShiftDown` | `native_scrolled` | how far a texture was moved round |
| `Player_UpdateControls` | `port_play_view_turned` | the mouse turned the view in this frame |
| `ModelPacket_SendToVu1`, `_WithVectors`, and the callers of `game_loop_a_send_vif1_light_packet` | `native_packet` | slots, props, items, unskinned actors, the weapon (Z + 2,000,000) |
| `Model_DrawLitTexturedStrips` | `native_strips_lit` | skinned actors |
| `Model_DrawEnvironmentMappedStrips` | `native_strips_lit`, `native_strips_environment` | the second for the parts that shine |
| `Model_DrawTexturedStrips`, `_OpaqueTextured`, `_Fogged`, `_OpaqueFogged`, `_Projected` | `native_strips_colour` | particles; context 2 |
| `Model_DrawSkyStrips` | `native_strips_sky` | F from the vertex's own place |
| `ModelShadow_ProjectOntoSurface` | `native_strips_shadow` | receiver's parts in reach of the caster |
| `GifPrim_DrawTexturedSprite`, `..Context2`, `_DrawSolidSprite`, `_DrawNearestSprite`, `func_00109090`, `Hud_DrawTexturedSprite`, `_SolidRectangle`, `_GrayRectangle` | `native_sprite` | text, panels, fades, letterbox |
| `GifPrim_DrawTexturedQuad`, `_DrawShadedTriangle`, `Hud_DrawTexturedQuad`, `_ShadedTexturedQuad`, `_ShadedTriangle` | `native_polygon` | the ripple reads the frame by its TEX0 |
| `MenuParticle_DrawAll` | `native_point` | |
| `TextLog_Flush` | `native_sprite` | the debug log's letters |
| a movie's picture | `port_native_movie_picture` | a frame of its own, 448 lines ([MOVIES.md](../MOVIES.md)) |

Never called in the game, so not hooked: `Model_DrawLitStrips`, `ModelShadow_Draw`, `ModelShadow_DrawSilhouette`, the
`Backdrop_*` functions, `Screen_DrawAfterimage`, `GifPrim_DrawWorldLine`.

## White slabs and green triangles

`er_model_view` shows two kinds of model that the game does not show as they are:

- **White slabs and strips**, about every second model of stages 2 and 3: a slot's `linked_model`, on which shadows fall. Its
  only reader that draws is `Stage_DrawActorShadows`, by `ModelShadow_ProjectOntoSurface`: the receiver's triangles with the
  round blob on them. (`ModelPacket_BindLinkedBoneMatrices` has no caller.) They never reach the picture white.
- **Bright green triangles**, 34 in stage 3, one in 13, seven each in 70 and 73: whole models of one triangle in slots of
  their own, sent by `Stage_DrawOpaqueModels` like any other. In stage 3 they lie 2,000 units under the ground. The PS2
  draws them too, so the native renderer does.

## Compared with the software renderer

`--renderer native --compare soft`, both of the same run. Share of pixels off by more than 8 in a channel:

| | |
| --- | --- |
| the title's loop with its movies, 7,200 vblanks | 0.00% |
| the boat scene | 0.00 to 0.31%, with `ER_SOFT_NO_MIPMAPS=1` |
| play, 749 pictures over 38 stages (`tools/stage_tour.py --plan views`) | median 0.00%, 2 over 1% (stage 12, below) |
| all round from four places, 1,280 pictures over 41 stages (`--plan turn`) | median 0.00%, 8 over 1% (stage 88, parts with no texture; one of stage 10) |
| at enemies, over 580 pictures (`--plan duel`, 16 stages; `--plan rings`, stages 17 and 60 to 62) | none over 1%; the most 0.38% |
| play with menus, 304 pictures over 38 stages (`--plan walk`), soft drawing every frame | none over 1%; the most, 0.96%, are menus |

Played, with the validation layer and no word from it: the story from New Game to the gate (`tools/story_test.py`, one
picture drawn in 150 vblanks), and
from New Game to the first fight in real time at 240 pictures a second. A turn beside six enemies at 240 a second (stages 0,
17, 61 and 62): each part of a close one comes and goes once, nothing goes on, off and on again.

As a new player gets it (4 samples, stages drawn twice as far, textures with depth, here at twice the size), against soft
runs of the walk and turn plans in every stage: 47 of 1,584 pictures had more than 5% of their 40x28 cells off. All were
looked at: walls and water next to the eye, textures with depth, and 11 menus that the reference had drawn wrongly
(`--draw-for-dumps` leaves out the frame a menu keeps; drawn in full, they agree). With `--pictures` a dumped picture is
one step newer than the reference's: a step is shown without waiting for its vblank.

What is left, and named:

- **Mipmaps.** A quarter of the models' strips read smaller copies of their textures from the disc when more than about 1,000
  units away (TEX1's K is -10, so the level is above 0 from W = 1024 on). The native renderer makes its own, and its
  strict picture reads the full size only: up to 7% of the boat scene, all of it speckle on the cliffs. With
  `ER_SOFT_NO_MIPMAPS=1` soft leaves them out too, and the difference goes.
- **Walls, ceilings, water and leaves next to the eye.** The PS2 drops their triangles and one sees through; ours are cut at
  the eye and stay. Only pictures as they are played have it (`--compare soft --as-played`): in duels in every stage, 360
  of 19,458 pictures had more than 5% of their cells off, nearly all for this. The rest were spells, since mended.
- **Textures without depth.** All that the CPU builds (people, effects, the sky, not shadows) carries Q 1, so its textures bend at
  the triangles' edges: the planks of the boat have kinks. The strict picture has that. The normal one is right, and
  `RenderSettings.bent_textures` brings the PS2's look back.
  Large layers of light change the most: in the fight with stage 1's boss (story step 3) the glow is wider and brighter as
  played than in soft, and the water's rings are whole circles, not broken arcs. Judged by the PS2's own rule on the same
  effects with every triangle cut into 16 x 16 or 24 x 24, where next to nothing is left to bend (share of 40x28 cells off by more than
  20, and light over the whole picture, both against that):

  | step 3, vblank | the PS2's | ours |
  | --- | --- | --- |
  | 4560 | 8.75%, light -6.78 | 0.00%, -0.02 |
  | 5200 | 6.34%, -4.40 | 0.00%, 0.00 |
  | 5560 | 19.46%, -5.08 | 0.00%, 0.00 |

  So the light is what the effect has, not more; the strict pictures of the three are at 0.00 to 0.01% of pixels, and with
  `bent_textures` the played ones at 0.00 to 0.09%. The body of stage 13's boss (step 19, up to 10.98%) is the same: with the
  same cuts ours and the PS2's rule agree to 0.00%. `render_test meshes` holds it with a made-up sheet of light.
- **Letters read without a filter** whose lines fall just between two texels: soft takes one, the native renderer the other.
- **Palettes not loaded.** The arms of stage 88's ogres have a TEX0 with CLD 0, "keep the palette there is": the PS2 draws
  them in that of whatever came before, each arm another. The native renderer gives every texture its own. With
  `ER_SOFT_ALL_PALETTES=1` soft does too, and the difference goes.
- **Two models in one plane** (stage 12's wall and a door's frame, up to 11%): the PS2's last bit of depth decides which
  is seen, and in the strict picture ours falls the other way. The normal picture has a rule (DESIGN.md, "Depth") and shows
  the wall, as the PS2 does for the most part. The wings of stage 4's moths lie in one plane within a model and flicker
  a little in both renderers.
- **Parts with no texture.** Some of the disc's triangles have a TEX0 of all but nothing, which the PS2 takes for one
  pixel in the middle of the frame buffer (stage 51's enemy has such a scrap, stage 88 whole pieces of floor: up to 7%).
  Here they have their material's own colour.
- **Rows of a floor seen straight on** (stage 10, 1.1% of one picture): two bands of speckle. Not traced; it looks like a
  texture row that is the same for the whole line and falls between two of the filter's 16 steps.

(All with `ER_SOFT_NO_MIPMAPS=1 ER_SOFT_ALL_PALETTES=1`.) `--draw-for-dumps` must not be used for menus: the kept frame behind them is then one that soft did not draw.

## AMD against NVIDIA

The same runs on both, as played (2026-12-22; an RTX 5080 and a Ryzen's own GPU): the title, the boat, a movie and 13
stages at 1280x896, fights in four stages and every ring at 640x448, and the menus. Up to 1.4% of a stage picture's
pixels are off by more than 2 levels of 255 (the boat 2.7%, a fight close up 4.3%), at most 0.2% by more than 16. It is
the anisotropic filter, which each maker builds its own way: without it 0.02% are off by more than 2 (stages 1 and 23,
the boat). The title, the movie and the menus are the same within 3 levels.

## For the developers

- `er_model_view --disc DISC` (port/game_render/tools) puts every model of every stage, the weapons and the particle
  models through the bridge without the game, and says what it counted. On the US disc: 2,611 packets and 1,930 strip
  models of the stages, 284,359 strips and 2,496,040 vertices, the same as a separate reader of the files counts; none
  empty, all to be seen but seven (slivers, or textures that are holes all over).
  167 draws name a texture the stage does not load: stages 15, 53, 60, 73, 88 and 97 to 99, by the disc's own data.
  `--pictures DIR` writes sheets of them, which are the game's content and stay off the repository.
- `ER_NATIVE_TAGS=1` draws every pixel in the colour of the draw that made it and lists the colours at the end.
- `ER_NATIVE_CHECKS=1` says which textures nobody loaded, and whose model data changes between draws and how often.
