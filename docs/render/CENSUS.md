# What the game draws

Every function of the decomp (`decomp/src/game`, pinned at f97f2e2f) that builds GIF, VIF or DMA data or sets GS
state, read 2026-12-21. The native renderer's design ([DESIGN.md](DESIGN.md)) rests on it. All of this is from the
source, the retail executable's tables and the four VU1 programs; nothing here has been run yet. What still needs a
running game is listed at the end.

Conventions: `RGBA` 0x80 is 1.0. "Over" is `Cs*As + Cd*(1-As)`, "add" `Cd + Cs*As`, "subtract" `Cd - Cs*As`, "mix f"
`Cs*(1-f) + Cd*f`. "Block" numbers are GS block addresses (256 bytes). ctx1 and ctx2 are the GS's two drawing contexts.

## 1. The frame

**Timing.** One pass of the main loop (`core/main.c`) is one `Display_SwapBuffers` (`core/display.c`), which waits for
one `sceGsSyncV(0)`. **The game steps at 60 Hz (59.94)**, with no frame skip and no time step: a slow frame slows the
game. Everything is counted in frames. `game_frame_counter` drives texture flipbooks, waves and pulses;
`game_clock_state.frames` the time of day (3,600 frames = one game hour), and with it light, fog and clear colour;
fades, status timers, particles and animation all step once a frame. So 60 pictures a second need no pictures
between; only rates above 60 do.

**Buffers.** NTSC, interlaced, `GS_MODE_FRAME` (`core/hw_init.c`). Two 640x224 CT32 colour buffers at blocks 0x0 and
0x8C0, one 32-bit Z buffer (PSMZ32) at 0x1180, textures from 0x1A40. ctx1 and ctx2 have a double buffer each, over the same
memory. Each vsync shows a new 640x224 picture, drawn half a line lower on one of the two fields
(`sceGsSetHalfOffset`): 448 lines in space, 224 in any one picture.

**Swap.** SyncV, half offset from the field, `sceGsSwapDBuff` for ctx1 then ctx2. Each sends its draw environment and a
clear, so the buffer and Z are cleared twice. The clear colour (`game_dbuff_clear_rgbaq`) is the stage's, moved by the
time of day and by some stage hooks. PS2 display: a frame is shown one vsync after it was begun.

**Order of a frame in play:**

| # | what | where |
| --- | --- | --- |
| 1 | swap, clear | `core/display.c` |
| 2 | first-person weapon model, **before the world**, with its own view matrix (Z numerator +2,000,000: nearer than all else) | `Player_StepWeaponModel`, inside the player's update |
| 3 | orb display (stage 90) | `Stage_UpdateOrbDisplay`, inside the stage's update hook |
| 4 | opaque: stage models, props, items, drops, actors, then the sky at the far end of Z | `Stage_DrawOpaqueModels` |
| 5 | the stage's draw hook | `stage_draw_table` |
| 6 | actor shadows onto their receivers | `Stage_DrawActorShadows` |
| 7 | translucent models and actors | `Stage_DrawTranslucentModelsAndOverlays` |
| 8 | full-screen status tints, particles, the stage's backup hook, fades, letterbox | same |
| 9 | shop and item pages, messages, HUD gauges | `ui/`, `item/` |
| 10 | the ring menu, when opened: a loop of its own over a copy of the frame | `core/ring_menu_loop.c` |

Because 2 and 3 run inside the update, "draw" is not a phase of the frame; the renderer must accept draws at any time
between two swaps.

## 2. Coordinates and depth

`D_001FF100 = sceVu0ViewScreenMatrix(512, 1, 0.5, 2048, 2048, 0, 16777215, 1, 65536)`. With `w` the distance in front
of the eye:

- `x = 2048 + 512 X/w`, `y = 2048 + 256 Y/w` (224-line units); the field of view across is 2 atan(320/512) = 64 degrees.
- `z = 16777471/w - 256`: larger is nearer, 0 at 65,536 units, 2^24 - 1 at 1 unit.
- fog `F = clamp(a + b/w, 0, 255)`, `a` and `b` from the stage's `fog_vec`; 255 is no fog. It is linear on the screen.

A script op (`save/save_w45_f.c`) changes the two focal lengths for scripted zooms. Z is a whole number in a 32-bit
buffer. One step of Z is about `w^2 / 16.8 M` units: 0.06 at 1,000, 6 at 10,000, 95 at 40,000. Tests are **GREATER**
nearly everywhere, so at equal Z **the first drawn wins** (the reverse of King's Field IV); shadows use GEQUAL.

**No clipping anywhere.** Both the EE and the VU1 paths drop any triangle with a corner outside the GS's 4096-pixel
range, behind the eye or nearer than 1 unit (the drawers of strips on the EE: 16 units). On the PS2, big triangles near
the camera therefore vanish.

## 3. The four VU1 programs

In `.vudata`, uploaded once by `gfx/vu1_upload.c`. All share one frame:

- Memory: view-screen matrix V at 0-3, bone matrix B at 4-7, light directions L at 0x0C-0x0F, light colours C and
  ambient at 0x10-0x13, fog at 0x14, two extra vectors at 0x40 and 0x41. Batches are double buffered (XTOP).
- At the start `M = V B`, and `N = L B` (3x3). Per vertex `p = M pos`, `(x,y,z) = p.xyz / p.w`,
  `F = clamp(fog.z + fog.w / p.w, 0, 255)`, `(S,T,Q) = uv.xyz / p.w` (uv.z is normally 1).
- The vertex's draw bit (ADC) is set, so its triangle is not drawn, when it or either of the two before it fails
  `|x-2048| <= 2047`, `|y-2048| <= 2047`, `0 <= z <= 2^24`.
- Two kicks a batch: the state (TEX0, TEX1), then the strip.

| program, address | colour | vertex | on the disc |
| --- | --- | --- | --- |
| 1, 0x200 | `min(255, (ambient + C max(0, N n)) * vertex colour)`, alpha 0x80 | position, normal, uv, colour | nearly all model packets (about 11,300) |
| 0, 0x400 | program 1's, plus a point light: `+ max(0, colour (1 - d/radius))`, d the distance from the vertex to the light. Neither N.L nor the vertex colour enters | same | 24 |
| 2, 0x000 | the vertex colour as it is, no light | position, uv, colour | none found |
| 3, 0x600 | flat 240 grey, alpha 0, no texture | position, normal, uv, colour | none found |

Program 0 takes the light in world space (0x40: position and radius, 0x41: colour) and turns it into the mesh's
space with the bone's 3x3, off-diagonal signs flipped. That equals the inverse only for a turn about a single axis; for
others the PS2's light is misplaced. The counts are of VIF call codes at a packet's alignment over the whole disc image;
programs 2 and 3 only match inside unrelated data.

## 4. The 3D draw lists

### Model packets (VIF1, VU1)

The common path. A model's file holds a ready VIF chain: per mesh a reference to its bone matrix, then strips, each
with TEX0, TEX1, a GIF tag and vertices of 0x40 bytes (position, normal, uv, colour as four floats each). The senders
(`ModelPacket_SendToVu1`, `...WithVectors`, `game_loop_a_send_vif1_light_packet`) put the matrices, lights, fog and
extra vectors in front.

- **Static** but for in-place edits: colours (`ModelPacket_SetColor`, `...SetMeshColor`), mirroring
  (`...MirrorAxes`), waving uv.z or normals (`func_001152D8`, `func_00115408`), swapped S and T (`func_00115AC8`), TEX0
  patches (`Model_SyncTextureBank` and others), PRIM bits (`core_w29_a_set_packet_prim_bits`).
- Placement is the instance's: `ModelInstance` bones, world matrix, light and colour matrices (`gfx/light_matrix.c`: three
  directional lights and ambient; the hit flash and per-entity tint are folded into the colour matrix).
- PRIM: strip, gouraud, textured, STQ; fog when the stage has it (`settings.unk_61`); blending for props, items and actors.

`ModelInstance.flags2`: 0x40 translucent pass, 8 point light (its radius flickered by `model_slot_callbacks`), 4 turned
to the camera, 0x20 environment mapped.

### Strips built by the EE and VU0

`gfx/model_strip_draw.c`, `gfx/model_gif_draw.c`: vertices transformed one triangle at a time, sent through the GIF.
Source: arrays of positions and normals, strips of indexed vertices (uv, colour).

| function | draws | shading |
| --- | --- | --- |
| `Model_DrawLitTexturedStrips` | two-bone skinned actors (`render_flags` 0x4000); ctx1 | program 1's light on the CPU; each part's first vertices use the linked bone, the rest their own |
| `Model_DrawEnvironmentMappedStrips` | the same with a second pass; ctx2, 0x3240 as the texture | uv from the reflected normal, Z +125 (2000 sixteenths), alpha fading with fog, blended |
| `Model_DrawSkyStrips` | the sky; ctx1 | ambient only, always at the far end, moved with the camera's pitch |
| `Model_DrawTexturedStrips`, `...Opaque...`, `...Fogged...`, `...OpaqueFogged...`, `Model_DrawProjectedStrips` | particles; ctx2 | vertex colour by the particle's colour |

Skinned actors far away fall back to the VU1 packet (`tex_ops_b_check_depth_cull`).

### Shadows

`Stage_DrawOpaqueModels` lists the receivers and casters. `ModelShadow_ProjectOntoSurface` draws, for each pair in
range, the **receiver's own triangles** again with the static round blob (0x3840, 64x64) projected straight down:
`uv = (caster-local xz + 50 s) / (100 s)`, clamped, triangles wholly outside left out. Subtract, vertex alpha 0x80, GEQUAL, no Z
write, Z numerator +1,000,000, no fog.

### Particles

`effect/particle_draw.c`, 512 slots, in this order: opaque; additive; 2D sprites; subtractive. Turned XYZ, ZYX or to the
camera. No Z write but for the opaque. FOGCOL is black for all of them. The menus have their own field of up to 2,048
points (`ui/menu_particle_draw.c`).

## 5. GS state by pass

| pass | alpha test | Z test, write | blend |
| --- | --- | --- | --- |
| opaque (ctx1) | alpha < 255, else dropped | GREATER, yes | opaque (over in ctx2) |
| shadows | colour only | GEQUAL, no | subtract |
| translucent models | colour only | GREATER, no | mix 0.5 |
| translucent actors | alpha < 255 | GREATER, yes | add; mix by the death timer when fading |
| translucent skinned actors | colour only | GREATER, no | `Cd + 1.25 Cs` |
| opaque particles | alpha < 255 | GREATER, yes | none |
| other particles | colour only | GREATER, no | add, subtract |
| 2D | none that drops a pixel | ALWAYS (the status tints GREATER at the nearest Z) | over, add, subtract |

"Alpha < 255" is the game's cut-out: **a texel of alpha 255 is a hole**. "Colour only" is NEVER with AFAIL FB_ONLY.
Stage 23's additive models use a third form, alpha < 255 with FB_ONLY: every texel adds its colour, holes write no Z.
Destination alpha is never tested (no DATE) or used in a blend. The 3D, `GifPrim_*`
and the UI's quads are bilinear, `Hud_DrawTexturedSprite` and text **nearest** (TEX1 0). CLAMP is repeat
except for the shadow blob. PABE, FBA, dithering, 16-bit frames and
scissors smaller than the frame are not used in play. AA1 is set on some 2D sprites.

The model files have more kinds than the usual textured strip (counts over all 55 stages, 179,892 packet strips):

- fans (460), strips without a texture (1,031), one colour a triangle (IIP 0, 676). A file's texture and blend bits are
  mostly overwritten: `core_w29_a_set_packet_prim_bits` sets TME, FGE and ABE of every strip when a stage loads, by the
  kind of model and whether the stage has fog. So a strip made without a texture gets one, with a TEX0 of 0: the PS2
  takes a pixel of its own frame for it.
- TEX0: 4% leave out the texture's alpha (TCC 0), 245 strips of actors are DECAL (the texture's colour, no light).
  TEX0 and TEX1 come in either order. A few hundred have a small number where TEX0 should be, left by the modelling tool.
- TEX1: 3,592 strips are nearest; about a quarter ask for mipmaps, with an L and K that reach the second level only
  some 1,000 units away.

## 6. Full-screen and 2D

- Everything 2D goes through `gfx/gif_prim.c`, `gfx/sprite_draw.c`, `ui/hud_draw.c` and `ui/hud_messages.c`: sprites,
  quads, gouraud triangles, solid rectangles, in 640x224 screen units.
- Status tints (damage, poison and others) are additive full-screen quads; fades 1-6 are subtractive or additive quads, or four
  gouraud triangles from the centre; the letterbox is two black rectangles.
- **Text**: every glyph is uploaded to the same place (0x3B20), then one sprite is drawn. A page of text is some hundreds of
  upload-and-draw pairs.
- **UI pages** are uploaded to 0x2640 just before drawing, several in one frame.
- The title (`func_00101F20`, an unmatched draft) uploads each full-screen picture in eight 1024x64 bands, drawing after each.
- Movies (`gfx/movie_*`) have a display setup of their own: decoded 16x16 CT32 blocks uploaded, one sprite a field.
- The debug text (`debug/text_log.c`) is flushed every loop, with nothing in it in normal play.

## 7. Textures

- PSMT8 with a CT32 palette nearly always; some T4 and CT32. Stage textures come as two 512x128 CT32 pages (blocks 0x1A40
  and 0x1E40) in which the T8 textures lie: **an 8-bit texture is read out of a 32-bit upload**, so the reader needs the GS's
  memory layout.
- On stages with `settings.profile_display`, those pages are uploaded again up to three times inside one frame
  (`tex_ops_a_load_vram_half`). **One address holds different textures in one frame.** Address is not identity.
- Animation: wrap-around scrolls in VRAM each frame (`GsVram_ShiftDown`: 0x3240 128x128 by 1 or 9 lines, 0x1F40 and
  0x2F40 256x256 by 8, 0x2040 64x64 by 1), a flipbook copied from 0x2A40 (16 pictures of 64x64), and the orbs' images uploaded
  one by one. All are periodic: 8 to 128 distinct contents each.
- Fixed places: UI page 0x2640 with palette 0x3C40; scrolled and environment map 0x3240, 0x3E60; shadow blob
  0x3840, 0x3FA0; HUD sheets 0x3940 to 0x3A30; quick item icon 0x3B00; glyph 0x3B20; palettes 0x3B40 to 0x3FFF; ring pictures
  0x2240 or 0x2340.

## 8. Draws that read or copy the frame

| what | how | when |
| --- | --- | --- |
| `Vram_BackupFrame`, `Vram_RestoreFrame` | the frame copied over the Z buffer (0x1180) and back | ring menu; stage 23's hook |
| `core_w44_b_draw_menu_overlay` | that copy drawn as the menu's background | ring menu |
| `Stage_DrawRippleOverlay` | the frame drawn onto itself as wobbling quads, three times, mix 0.5 | stage 1's hook while flag 0x49 is set |

While the ring menu runs, the double buffer has no Z.

Stage hooks that draw: 1 (ripple), 23 (`func_00128EB8`: pulsing coloured models, one bone drawn apart), 71
(`func_00129900`: additive packet, flat subtractive actor), 90 (`func_00129C70`: a fade script, an orb).

## 9. Drawing code nothing calls

No caller in the sources, the drafts or the data tables: the silhouette shadow (`ModelShadow_DrawSilhouette`,
`ModelShadow_Draw`, with its 256x128 target), the three `Backdrop_*` functions, `Screen_DrawAfterimage`, the frame copies
in `gfx_w32_g.c`, `GifPrim_DrawWorldLine`, `Model_DrawLitStrips`, `GsVram_ShiftLeft`, `...ShiftUp`, `...CopyRect`,
`stage_model_draw_alt_pass`, `tex_ops_b_select_lod_packet`, `gfx_w28_c_draw_center_flash_quad`,
`gfx_w28_h_send_vif1_part`, `game_loop_a_send_vif1_matrix_packet`, `tex_ops_a_load_vram_pair`. They need no native form. The
port should make them stop with a message, so that a wrong conclusion here is noticed.

## 10. Culling

- `gfx/model_cull.c`: a box of distance (`cull_distance_steps * 300`), then the model's origin against screen limits that
  tighten with distance, tuned for 4:3 at 64 degrees.
- `Model_DrawLitTexturedStrips` and its kin skip a part whose vertices are all outside the 640x224 view plus a margin.
- `ModelInstance.flags` 0x20: hidden by area.

For a wider view only the first matters (DESIGN.md, Size and shape): the native renderer takes a model before the parts are
skipped, areas do not depend on the view, and particles are not culled.

## 11. To confirm in a running game

- Whether any "over" draw has a source alpha above 1.0 (0x80), which fixed-function blending cannot do.
- That section 9's functions are never reached.
- Draws, triangles and textures a frame in the heaviest stages.
- Which packets edited in place change every frame (`ER_NATIVE_CHECKS=1` counts them by tag).
