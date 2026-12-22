# From the game's draw functions to the renderer

`port/include/port/native_draw.h` is what the game's patched functions call; `port/game_render/` turns it into
`port/render/render.h`. The calls take the game's own numbers (GS registers, 1/16 pixels, `sceVu0FMATRIX`, its model
data as it lies in memory) and none of its types. They return at once when the native renderer is off.

A patched function says its draw and, unless the packets are wanted too (`--compare`), leaves before it makes any:

```c
    if (port_native_on) {
        native_sprite(...);
        if (!port_native_packets_too) {
            return;
        }
    }
```

What depends on the game's structs (`ModelInstance`, `Bone`) is in `work/src/game/gfx/native_models.c`, so that the model
functions' patches are one call each.

## Which says what

| the game's function | the bridge's | |
| --- | --- | --- |
| `Display_SwapBuffers`, `Display_SwapMainBuffer` | `native_frame_end`, `native_frame_begin` | the clear colour and TEST from the draw environment |
| `Vram_BackupFrame` | `native_frame_backup` | block 0x1180 is the kept frame from then on |
| `Vram_RestoreFrame` | a full-screen sprite of the kept frame | |
| `GsState_SetAlpha`, `_SetTest`, `_SetFogColor`, `_SetStageDefaults`, `_SetBlackFogDefaults` | `native_alpha`, `native_test`, `native_fog_colour` | context 1 is 1, anything else 2 |
| `sceGsExecLoadImage`, `sceGsExecStoreImage` | `native_upload`, `native_download` | all textures, glyphs, scrolls |
| `GsVram_CopyRect`, `_CopyRectReverse` | `native_copy` | |
| where `world_view_matrix` is made from `D_001FF180` | `native_camera` | |
| stage change, teleport | `native_camera_cut` | |
| `ModelPacket_SendToVu1`, `_WithVectors`, `game_loop_a_send_vif1_light_packet`, `_matrix_packet` | `native_packet` | slots, props, items, unskinned actors, the weapon (Z + 2,000,000) |
| `Model_DrawLitTexturedStrips` | `native_strips_lit` | skinned actors |
| `Model_DrawEnvironmentMappedStrips` | `native_strips_lit`, `native_strips_environment` | the second for the parts that shine |
| `Model_DrawTexturedStrips`, `_OpaqueTextured`, `_Fogged`, `_OpaqueFogged`, `_Projected` | `native_strips_colour` | particles; context 2 |
| `Model_DrawSkyStrips` | `native_strips_sky` | F from the vertex's own place |
| `ModelShadow_ProjectOntoSurface` | `native_strips_shadow` | receiver's parts in reach of the caster |
| `GifPrim_DrawTexturedSprite`, `..Context2`, `_DrawSolidSprite`, `_DrawNearestSprite`, `func_00109090`, `Hud_DrawTexturedSprite`, `_SolidRectangle`, `_GrayRectangle` | `native_sprite` | text, panels, fades, letterbox |
| `GifPrim_DrawTexturedQuad`, `_DrawShadedTriangle`, `Hud_DrawTexturedQuad`, `_ShadedTexturedQuad`, `_ShadedTriangle` | `native_polygon` | the ripple reads the frame by its TEX0 |
| `MenuParticle_DrawAll` | `native_point` | |
| the movie player's own upload | `native_upload` and a sprite | not done |

Never called in the game, so not hooked: `Model_DrawLitStrips`, `ModelShadow_Draw`, `ModelShadow_DrawSilhouette`, the
`Backdrop_*` functions, `Screen_DrawAfterimage`, `GifPrim_DrawWorldLine`.

## For the developers

- `er_model_view --disc DISC` (port/game_render/tools) puts every model of every stage, the weapons and the particle
  models through the bridge without the game, and says what it counted. On the US disc: 2,611 packets and 1,930 strip
  models of the stages, 284,359 strips and 2,496,040 vertices, the same as a separate reader of the files counts; none
  empty, all to be seen but seven (slivers, or textures that are holes all over).
  167 draws name a texture the stage does not load: stages 15, 53, 60, 73, 88 and 97 to 99, by the disc's own data.
  `--pictures DIR` writes sheets of them, which are the game's content and stay off the repository.
- `ER_NATIVE_TAGS=1` draws every pixel in the colour of the draw that made it and lists the colours at the end.
- `ER_NATIVE_CHECKS=1` says which textures nobody loaded, and whose model data changes between draws and how often.
