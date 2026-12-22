/* Written by tools/game_data.py: do not edit. Names, addresses and layouts only; the values come from the disc.

   The data symbols whose C type holds pointers beside other fields: defined with that type, so with the PC's
   layout, and a description of each type that pairs the PS2's offsets with the PC's. A line that fails to
   compile means the type changed: run the tool again. */
#include "common.h"
#include "game/core.h"
#include "game_work.h"
#include "actor.h"
#include "game/libdev.h"
#include "game/item.h"
#include "core/core_w28_a.h"
#include "game/gfx.h"
#include "game/map.h"
#include "particle.h"
#include "game/entity.h"
#include "game/debug.h"
#include "game/enemy.h"
#include "enemy/enemy_ai.h"
#include "game/sound.h"
#include "gfx/movie.h"
#include "save/save_ops.h"
#include "item/item_act_g.h"
#include "game/script.h"

#include "../record_fields.h"

extern DebugTuneS32 D_0032FB98[];
extern DebugTuneF32 entity_tuner_fields[];

typedef __typeof__(memory_arena_work) Record_MemoryArena;
static const PortField fields_MemoryArena[] = {
    POINTERS(Record_MemoryArena, stage_header, 0x0, 0x4),
    POINTERS(Record_MemoryArena, primary_base, 0x4, 0x4),
    POINTERS(Record_MemoryArena, tail_base, 0x8, 0x4),
    POINTERS(Record_MemoryArena, primary_cursor, 0xC, 0x4),
    POINTERS(Record_MemoryArena, tail_cursor, 0x10, 0x4),
    POINTERS(Record_MemoryArena, script_code, 0x14, 0x4),
    POINTERS(Record_MemoryArena, tex_table, 0x18, 0x4),
    POINTERS(Record_MemoryArena, alt_tex_table, 0x1C, 0x4),
    POINTERS(Record_MemoryArena, mid_base, 0x20, 0x4),
    POINTERS(Record_MemoryArena, vram_buf_b, 0x24, 0x4),
    BYTES(Record_MemoryArena, pad_28, 0x28, 0x4),
    POINTERS(Record_MemoryArena, icon_tex_buf, 0x2C, 0x4),
    POINTERS(Record_MemoryArena, model_slots, 0x30, 0x4),
    POINTERS(Record_MemoryArena, prop_slots, 0x34, 0x4),
    POINTERS(Record_MemoryArena, actor_slots, 0x38, 0x4),
    POINTERS(Record_MemoryArena, item_slots, 0x3C, 0x4),
    POINTERS(Record_MemoryArena, linked_slots, 0x40, 0x4),
    BYTES(Record_MemoryArena, pad_44, 0x44, 0x4),
    POINTERS(Record_MemoryArena, actor_linked_slots, 0x48, 0x4),
};
RECORD(MemoryArena, 0x4C);

typedef __typeof__(cd_archive_state) Record_CdArchiveState;
static const PortField fields_CdArchiveState[] = {
    BYTES(Record_CdArchiveState, file, 0x0, 0x20),
    BYTES(Record_CdArchiveState, read_mode, 0x20, 0x4),
    BYTES(Record_CdArchiveState, active_entry, 0x24, 0x4),
    BYTES(Record_CdArchiveState, sector_count, 0x28, 0x4),
    BYTES(Record_CdArchiveState, last_completed, 0x2C, 0x4),
    POINTERS(Record_CdArchiveState, read_buf, 0x30, 0x4),
};
RECORD(CdArchiveState, 0x34);

typedef __typeof__(player_render_work) Record_PlayerRenderWork;
static const PortField fields_PlayerRenderWork[] = {
    BYTES(Record_PlayerRenderWork, camera_matrix, 0x0, 0x40),
    BYTES(Record_PlayerRenderWork, anchor_pos, 0x40, 0x10),
    BYTES(Record_PlayerRenderWork, anchor_rot, 0x50, 0x10),
    BYTES(Record_PlayerRenderWork, fly_velocity, 0x60, 0x10),
    BYTES(Record_PlayerRenderWork, fog_scroll_delta, 0x70, 0xC),
    BYTES(Record_PlayerRenderWork, pad_7C, 0x7C, 0x4),
    BYTES(Record_PlayerRenderWork, cam_vec_a, 0x80, 0x10),
    BYTES(Record_PlayerRenderWork, cam_vec_b, 0x90, 0x10),
    BYTES(Record_PlayerRenderWork, cam_vec_c, 0xA0, 0x10),
    BYTES(Record_PlayerRenderWork, cam_vec_d, 0xB0, 0x10),
    BYTES(Record_PlayerRenderWork, pad_C0, 0xC0, 0x1),
    BYTES(Record_PlayerRenderWork, swings_left, 0xC1, 0x1),
    BYTES(Record_PlayerRenderWork, pad_C2, 0xC2, 0x1),
    BYTES(Record_PlayerRenderWork, platform_active, 0xC3, 0x1),
    BYTES(Record_PlayerRenderWork, unk_C4, 0xC4, 0x1),
    BYTES(Record_PlayerRenderWork, falling, 0xC5, 0x1),
    BYTES(Record_PlayerRenderWork, climbing, 0xC6, 0x1),
    BYTES(Record_PlayerRenderWork, unk_C7, 0xC7, 0x1),
    BYTES(Record_PlayerRenderWork, walk_phase, 0xC8, 0x2),
    BYTES(Record_PlayerRenderWork, pad_CA, 0xCA, 0x2),
    BYTES(Record_PlayerRenderWork, fall_frames, 0xCC, 0x2),
    BYTES(Record_PlayerRenderWork, climb_frames, 0xCE, 0x2),
    BYTES(Record_PlayerRenderWork, pad_D0, 0xD0, 0x8),
    POINTERS(Record_PlayerRenderWork, platform_actor, 0xD8, 0x4),
    BYTES(Record_PlayerRenderWork, radius, 0xDC, 0x4),
    BYTES(Record_PlayerRenderWork, height, 0xE0, 0x4),
    BYTES(Record_PlayerRenderWork, eye_height_offset, 0xE4, 0x4),
    BYTES(Record_PlayerRenderWork, walk_bob_height, 0xE8, 0x4),
    BYTES(Record_PlayerRenderWork, floor_height, 0xEC, 0x4),
    BYTES(Record_PlayerRenderWork, pad_F0, 0xF0, 0x1),
    BYTES(Record_PlayerRenderWork, spell_hit_flags, 0xF1, 0x1),
    BYTES(Record_PlayerRenderWork, pad_F2, 0xF2, 0x2),
    BYTES(Record_PlayerRenderWork, cam_dist, 0xF4, 0x4),
    POINTERS(Record_PlayerRenderWork, interaction_target, 0xF8, 0x4),
    POINTERS(Record_PlayerRenderWork, model_data, 0xFC, 0x4),
    BYTES(Record_PlayerRenderWork, cam_path, 0x100, 0x40),
    BYTES(Record_PlayerRenderWork, swing_hit_bits, 0x140, 0x20),
    BYTES(Record_PlayerRenderWork, pickup_index, 0x160, 0x1),
    BYTES(Record_PlayerRenderWork, pickup_source, 0x161, 0x1),
    BYTES(Record_PlayerRenderWork, pickup_frame, 0x162, 0x1),
    BYTES(Record_PlayerRenderWork, floor_kind, 0x163, 0x1),
    BYTES(Record_PlayerRenderWork, unk_164, 0x164, 0x2),
    BYTES(Record_PlayerRenderWork, stage_floor_index, 0x166, 0x2),
    BYTES(Record_PlayerRenderWork, pad_168, 0x168, 0x4),
    BYTES(Record_PlayerRenderWork, input_lock_frames, 0x16C, 0x4),
    BYTES(Record_PlayerRenderWork, death_frames, 0x170, 0x2),
    BYTES(Record_PlayerRenderWork, accessory_id, 0x172, 0x1),
    BYTES(Record_PlayerRenderWork, pad_173, 0x173, 0x1),
    BYTES(Record_PlayerRenderWork, mask_174, 0x174, 0x4),
    BYTES(Record_PlayerRenderWork, mask_178, 0x178, 0x4),
    BYTES(Record_PlayerRenderWork, mask_17C, 0x17C, 0x4),
    BYTES(Record_PlayerRenderWork, mask_180, 0x180, 0x4),
    BYTES(Record_PlayerRenderWork, mask_184, 0x184, 0x4),
    BYTES(Record_PlayerRenderWork, mask_188, 0x188, 0x4),
    BYTES(Record_PlayerRenderWork, mask_18C, 0x18C, 0x4),
    BYTES(Record_PlayerRenderWork, mask_190, 0x190, 0x4),
    BYTES(Record_PlayerRenderWork, aura_timers, 0x194, 0x10),
    BYTES(Record_PlayerRenderWork, items_bought, 0x1A4, 0x4),
    BYTES(Record_PlayerRenderWork, pad_mode, 0x1A8, 0x4),
    BYTES(Record_PlayerRenderWork, pressure_scale, 0x1AC, 0x4),
    BYTES(Record_PlayerRenderWork, recoil_flag_a, 0x1B0, 0x1),
    BYTES(Record_PlayerRenderWork, recoil_flag_b, 0x1B1, 0x1),
    BYTES(Record_PlayerRenderWork, recoil_timer, 0x1B2, 0x2),
    BYTES(Record_PlayerRenderWork, pad_1B4, 0x1B4, 0x4),
    BYTES(Record_PlayerRenderWork, rumble_power, 0x1B8, 0x2),
    BYTES(Record_PlayerRenderWork, rumble_timer, 0x1BA, 0x2),
    BYTES(Record_PlayerRenderWork, unk_1BC, 0x1BC, 0x2),
    BYTES(Record_PlayerRenderWork, unk_1BE, 0x1BE, 0x2),
    BYTES(Record_PlayerRenderWork, pad_1C0, 0x1C0, 0x40),
};
RECORD(PlayerRenderWork, 0x200);

typedef __typeof__(player_actor_slot) Record_ActorCtrl;
static const PortField fields_ActorCtrl[] = {
    POINTERS(Record_ActorCtrl, actor, 0x0, 0x4),
    BYTES(Record_ActorCtrl, entity_id, 0x4, 0x2),
    BYTES(Record_ActorCtrl, bit_index, 0x6, 0x1),
    BYTES(Record_ActorCtrl, active, 0x7, 0x1),
    BYTES_AT_LEAST(Record_ActorCtrl, work, 0x8, 0x4C),
    BYTES(Record_ActorCtrl, floor_height, 0x54, 0x4),
    BYTES(Record_ActorCtrl, motion, 0x58, 0x8),
    BYTES(Record_ActorCtrl, unk_60, 0x60, 0x1),
    BYTES(Record_ActorCtrl, mark_expired, 0x61, 0x1),
    BYTES(Record_ActorCtrl, unk_62, 0x62, 0x1),
    BYTES(Record_ActorCtrl, unk_63, 0x63, 0x1),
    BYTES(Record_ActorCtrl, health, 0x64, 0x2),
    BYTES(Record_ActorCtrl, hit_damage, 0x66, 0x2),
    BYTES(Record_ActorCtrl, player_damage, 0x68, 0x2),
    BYTES(Record_ActorCtrl, unk_6A, 0x6A, 0x2),
    BYTES(Record_ActorCtrl, step_timer, 0x6C, 0x2),
    BYTES(Record_ActorCtrl, step_state, 0x6E, 0x2),
    BYTES(Record_ActorCtrl, prev_step_timer, 0x70, 0x2),
    BYTES(Record_ActorCtrl, prev_step_state, 0x72, 0x2),
    BYTES_FROM(Record_ActorCtrl, wait_timer, 0x74, 0xA),
    BYTES(Record_ActorCtrl, unk_78, 0x78, 0x1),
    BYTES(Record_ActorCtrl, voice_id, 0x79, 0x1),
    BYTES(Record_ActorCtrl, spell_mark, 0x7A, 0x2),
    BYTES(Record_ActorCtrl, unk_7C, 0x7C, 0x2),
    BYTES(Record_ActorCtrl, spell_rank, 0x7E, 0x2),
    BYTES(Record_ActorCtrl, anchor_pos, 0x80, 0x10),
    BYTES(Record_ActorCtrl, velocity, 0x90, 0x10),
    BYTES(Record_ActorCtrl, fly_dir, 0xA0, 0x10),
    BYTES(Record_ActorCtrl, gravity, 0xB0, 0x4),
    BYTES(Record_ActorCtrl, push_scale, 0xB4, 0x4),
    POINTERS(Record_ActorCtrl, step_fn, 0xB8, 0x4),
    POINTERS(Record_ActorCtrl, prev_step_fn, 0xBC, 0x4),
    POINTERS(Record_ActorCtrl, on_update, 0xC0, 0x4),
    POINTERS(Record_ActorCtrl, on_hit_a, 0xC4, 0x4),
    POINTERS(Record_ActorCtrl, on_hit_b, 0xC8, 0x4),
    POINTERS(Record_ActorCtrl, on_damage, 0xCC, 0x4),
    POINTERS(Record_ActorCtrl, on_weapon_hit, 0xD0, 0x4),
    POINTERS(Record_ActorCtrl, on_check_guard, 0xD4, 0x4),
    POINTERS(Record_ActorCtrl, on_alert, 0xD8, 0x4),
    POINTERS(Record_ActorCtrl, on_in_range, 0xDC, 0x4),
    POINTERS(Record_ActorCtrl, unk_E0, 0xE0, 0x4),
    BYTES(Record_ActorCtrl, sight_range, 0xE4, 0x4),
    POINTERS(Record_ActorCtrl, parent, 0xE8, 0x4),
    POINTERS(Record_ActorCtrl, child, 0xEC, 0x4),
    POINTERS(Record_ActorCtrl, sibling, 0xF0, 0x4),
    BYTES(Record_ActorCtrl, pad_F4, 0xF4, 0x4),
    POINTERS(Record_ActorCtrl, unk_F8, 0xF8, 0x4),
    BYTES(Record_ActorCtrl, pad_FC, 0xFC, 0x4),
    BYTES(Record_ActorCtrl, status_timers, 0x100, 0x10),
    BYTES(Record_ActorCtrl, target_a, 0x110, 0x10),
    BYTES(Record_ActorCtrl, cam_rot, 0x120, 0x10),
    POINTERS(Record_ActorCtrl, target_pos, 0x130, 0x4),
    POINTERS(Record_ActorCtrl, target_rot, 0x134, 0x4),
    BYTES(Record_ActorCtrl, target_range, 0x138, 0x18),
    BYTES(Record_ActorCtrl, aux, 0x150, 0x18),
    BYTES(Record_ActorCtrl, pad_168, 0x168, 0x18),
};
RECORD(ActorCtrl, 0x180);

typedef __typeof__(player_actor_data) Record_ModelInstance;
static const PortField fields_ModelInstance[] = {
    BYTES(Record_ModelInstance, model_id, 0x0, 0x2),
    BYTES(Record_ModelInstance, flags, 0x2, 0x2),
    BYTES(Record_ModelInstance, part_count, 0x4, 0x2),
    BYTES(Record_ModelInstance, mesh_count, 0x6, 0x2),
    POINTERS(Record_ModelInstance, part_defs, 0x8, 0x4),
    POINTERS(Record_ModelInstance, ctrl, 0xC, 0x4),
    BYTES(Record_ModelInstance, view_mat, 0x10, 0x40),
    BYTES(Record_ModelInstance, world_mat, 0x50, 0x40),
    BYTES(Record_ModelInstance, pos, 0x90, 0x10),
    BYTES(Record_ModelInstance, rot, 0xA0, 0x10),
    BYTES(Record_ModelInstance, scale, 0xB0, 0x10),
    BYTES(Record_ModelInstance, color, 0xC0, 0x10),
    BYTES(Record_ModelInstance, packet_vector, 0xD0, 0x10),
    POINTERS(Record_ModelInstance, bones, 0xE0, 0x4),
    POINTERS(Record_ModelInstance, anim_bank, 0xE4, 0x4),
    BYTES(Record_ModelInstance, render_flags, 0xE8, 0x2),
    BYTES(Record_ModelInstance, flags2, 0xEA, 0x2),
    POINTERS(Record_ModelInstance, omd_packet_end, 0xEC, 0x4),
    POINTERS(Record_ModelInstance, omd_slots, 0xF0, 0x4),
    POINTERS(Record_ModelInstance, op2_extra, 0xF4, 0x4),
    POINTERS(Record_ModelInstance, hmd_data, 0xF8, 0x4),
    POINTERS(Record_ModelInstance, info, 0xFC, 0x4),
    BYTES(Record_ModelInstance, vmd_count, 0x100, 0x4),
    POINTERS(Record_ModelInstance, vmd_data, 0x104, 0x4),
    BYTES(Record_ModelInstance, pad_108, 0x108, 0x8),
    BYTES(Record_ModelInstance, range_sq, 0x110, 0x4),
    BYTES(Record_ModelInstance, radius, 0x114, 0x4),
    BYTES(Record_ModelInstance, height, 0x118, 0x4),
    POINTERS(Record_ModelInstance, data, 0x11C, 0x4),
    BYTES(Record_ModelInstance, limits, 0x120, 0x10),
    BYTES(Record_ModelInstance, engage_range, 0x130, 0x4),
    POINTERS(Record_ModelInstance, alt_packet_end, 0x134, 0x4),
    POINTERS(Record_ModelInstance, linked_model, 0x138, 0x4),
    POINTERS(Record_ModelInstance, sub_omd_slots, 0x13C, 0x4),
    POINTERS(Record_ModelInstance, point_light, 0x140, 0x4),
    BYTES(Record_ModelInstance, pad_144, 0x144, 0x2),
    BYTES(Record_ModelInstance, loop_mask, 0x146, 0x1),
    BYTES(Record_ModelInstance, anim_flags, 0x147, 0x1),
    BYTES(Record_ModelInstance, channel_anims, 0x148, 0x8),
    BYTES(Record_ModelInstance, death_frames, 0x150, 0x2),
    BYTES(Record_ModelInstance, flash_timer, 0x152, 0x2),
    POINTERS(Record_ModelInstance, sub_packet_end, 0x154, 0x4),
    BYTES(Record_ModelInstance, model_index, 0x158, 0x2),
    BYTES(Record_ModelInstance, unk_15A, 0x15A, 0x1),
    BYTES(Record_ModelInstance, tex_bank_shifted, 0x15B, 0x1),
    BYTES(Record_ModelInstance, tune_scale, 0x15C, 0x4),
    BYTES(Record_ModelInstance, pad_160, 0x160, 0x20),
};
RECORD(ModelInstance, 0x180);

typedef __typeof__(spell_damage_attacker_buf) Record_DamageTarget;
static const PortField fields_DamageTarget[] = {
    POINTERS(Record_DamageTarget, attack, 0x0, 0x4),
    POINTERS(Record_DamageTarget, resist_table, 0x4, 0x4),
    BYTES(Record_DamageTarget, status_resist_mask, 0x8, 0x2),
    BYTES(Record_DamageTarget, pad_0A, 0xA, 0x2),
    POINTERS(Record_DamageTarget, status_timers, 0xC, 0x4),
    BYTES(Record_DamageTarget, unk_10, 0x10, 0x4),
};
RECORD(DamageTarget, 0x14);

typedef __typeof__(D_002044E0) Record_AnimBank;
static const PortField fields_AnimBank[] = {
    POINTERS(Record_AnimBank, clips, 0x0, 0x80),
    POINTERS(Record_AnimBank, tracks, 0x80, 0x80),
    BYTES(Record_AnimBank, clip_count, 0x100, 0x1),
    BYTES(Record_AnimBank, active_slot, 0x101, 0x1),
    BYTES(Record_AnimBank, frame_timer, 0x102, 0x2),
    BYTES(Record_AnimBank, pad_104, 0x104, 0xC),
};
RECORD(AnimBank, 0x110);

typedef __typeof__(static_clip_bones[0]) Record_Bone;
static const PortField fields_Bone[] = {
    BYTES(Record_Bone, mat, 0x0, 0x40),
    BYTES(Record_Bone, local_pos, 0x40, 0x10),
    BYTES(Record_Bone, rot, 0x50, 0x10),
    BYTES(Record_Bone, scale, 0x60, 0x10),
    POINTERS(Record_Bone, child, 0x70, 0x4),
    POINTERS(Record_Bone, sibling, 0x74, 0x4),
    BYTES(Record_Bone, hidden, 0x78, 0x1),
    BYTES(Record_Bone, environment_mapped, 0x79, 0x1),
    BYTES(Record_Bone, unk_7A, 0x7A, 0x2),
    BYTES(Record_Bone, keyframe_idx, 0x7C, 0x4),
    BYTES(Record_Bone, pad_80, 0x80, 0x4),
    POINTERS(Record_Bone, verts, 0x84, 0x4),
    BYTES(Record_Bone, skip_anim, 0x88, 0x1),
    BYTES(Record_Bone, anim_id, 0x89, 0x1),
    BYTES(Record_Bone, channel_mask, 0x8A, 0x1),
    BYTES(Record_Bone, pad_8B, 0x8B, 0x1),
    BYTES(Record_Bone, frame_timer, 0x8C, 0x2),
    BYTES(Record_Bone, pad_8E, 0x8E, 0x12),
};
RECORD(Bone, 0xA0);

typedef __typeof__(D_002103B0) Record_ItemTexState;
static const PortField fields_ItemTexState[] = {
    BYTES(Record_ItemTexState, state, 0x0, 0x4),
    BYTES(Record_ItemTexState, gem_cursor, 0x4, 0x2),
    BYTES(Record_ItemTexState, fade_timer, 0x6, 0x2),
    BYTES(Record_ItemTexState, frame_count, 0x8, 0x4),
    POINTERS(Record_ItemTexState, magic_tex_buf, 0xC, 0x4),
    BYTES(Record_ItemTexState, vars, 0x10, 0x10),
    BYTES(Record_ItemTexState, timer, 0x20, 0x4),
    POINTERS(Record_ItemTexState, icon_tex_buf, 0x24, 0x4),
    BYTES(Record_ItemTexState, unk_28, 0x28, 0x4),
    BYTES(Record_ItemTexState, slot_idx, 0x2C, 0x4),
    BYTES(Record_ItemTexState, upload_active, 0x30, 0x4),
    BYTES(Record_ItemTexState, backdrop_alpha, 0x34, 0x4),
    BYTES(Record_ItemTexState, pad_38, 0x38, 0x7C8),
};
RECORD(ItemTexState, 0x800);

typedef __typeof__(item_drops[0]) Record_ItemDrop;
static const PortField fields_ItemDrop[] = {
    POINTERS(Record_ItemDrop, model, 0x0, 0x4),
    BYTES(Record_ItemDrop, timer, 0x4, 0x4),
    BYTES(Record_ItemDrop, active, 0x8, 0x2),
    BYTES(Record_ItemDrop, kind, 0xA, 0x1),
    BYTES(Record_ItemDrop, pad_0B, 0xB, 0x5),
    BYTES(Record_ItemDrop, state, 0x10, 0x10),
    BYTES(Record_ItemDrop, fall, 0x20, 0x10),
};
RECORD(ItemDrop, 0x30);

typedef __typeof__(memory_work_buf_primary[0]) Record_Particle;
static const PortField fields_Particle[] = {
    BYTES(Record_Particle, active, 0x0, 0x2),
    BYTES(Record_Particle, sub_state, 0x2, 0x1),
    BYTES(Record_Particle, flags, 0x3, 0x1),
    POINTERS(Record_Particle, model, 0x4, 0x4),
    BYTES(Record_Particle, type, 0x8, 0x4),
    BYTES(Record_Particle, timer, 0xC, 0x4),
    BYTES(Record_Particle, pos, 0x10, 0x10),
    BYTES(Record_Particle, rot, 0x20, 0x10),
    BYTES(Record_Particle, scale, 0x30, 0x10),
    BYTES(Record_Particle, color, 0x40, 0x10),
    BYTES(Record_Particle, duration, 0x50, 0x4),
    BYTES(Record_Particle, fade_start, 0x54, 0x4),
    BYTES(Record_Particle, pad_58, 0x58, 0xC),
    BYTES(Record_Particle, pitch_idx, 0x64, 0x4),
    BYTES(Record_Particle, yaw_idx, 0x68, 0x4),
    BYTES(Record_Particle, pad_6C, 0x6C, 0x2),
    BYTES(Record_Particle, spawn_flags, 0x6E, 0x1),
    BYTES(Record_Particle, pad_6F, 0x6F, 0x1),
    BYTES_AT_LEAST(Record_Particle, work, 0x70, 0x20),
};
RECORD(Particle, 0x90);

typedef __typeof__(menu_spell_slots[0]) Record_Spell;
static const PortField fields_Spell[] = {
    BYTES(Record_Spell, active, 0x0, 0x2),
    BYTES(Record_Spell, spell_id, 0x2, 0x2),
    BYTES(Record_Spell, timer, 0x4, 0x4),
    POINTERS(Record_Spell, owner, 0x8, 0x4),
    BYTES(Record_Spell, flags, 0xC, 0x4),
    BYTES(Record_Spell, max_timer, 0x10, 0x4),
    BYTES(Record_Spell, sub_timer, 0x14, 0x4),
    BYTES(Record_Spell, state, 0x18, 0x4),
    BYTES(Record_Spell, phase_timer, 0x1C, 0x4),
    POINTERS(Record_Spell, target, 0x20, 0x4),
    BYTES_AT_LEAST(Record_Spell, work, 0x24, 0x2C),
    BYTES(Record_Spell, pos, 0x50, 0x10),
    BYTES(Record_Spell, rot, 0x60, 0x10),
    POINTERS(Record_Spell, attack, 0x70, 0x4),
    POINTERS(Record_Spell, meta, 0x74, 0x4),
    BYTES(Record_Spell, active_flag, 0x78, 0x1),
    BYTES(Record_Spell, pad_79, 0x79, 0x2),
    BYTES(Record_Spell, se_slot, 0x7B, 0x1),
    BYTES(Record_Spell, pad_7C, 0x7C, 0x4),
    BYTES_AT_LEAST(Record_Spell, extra, 0x80, 0x20),
};
RECORD(Spell, 0xA0);

typedef __typeof__(actor_debug_menu[0]) Record_ActorDebugMenuEntry;
static const PortField fields_ActorDebugMenuEntry[] = {
    POINTERS(Record_ActorDebugMenuEntry, label, 0x0, 0x4),
    POINTERS(Record_ActorDebugMenuEntry, step, 0x4, 0x4),
};
RECORD(ActorDebugMenuEntry, 0x8);

typedef __typeof__(D_0032FB98[0]) Record_DebugTuneS32;
static const PortField fields_DebugTuneS32[] = {
    POINTERS(Record_DebugTuneS32, label, 0x0, 0x4),
    POINTERS(Record_DebugTuneS32, value, 0x4, 0x4),
    BYTES(Record_DebugTuneS32, step, 0x8, 0x4),
    BYTES(Record_DebugTuneS32, min_val, 0xC, 0x4),
    BYTES(Record_DebugTuneS32, max_val, 0x10, 0x4),
};
RECORD(DebugTuneS32, 0x14);

typedef __typeof__(entity_tuner_fields[0]) Record_DebugTuneF32;
static const PortField fields_DebugTuneF32[] = {
    POINTERS(Record_DebugTuneF32, label, 0x0, 0x4),
    POINTERS(Record_DebugTuneF32, value, 0x4, 0x4),
    BYTES(Record_DebugTuneF32, step, 0x8, 0x4),
    BYTES(Record_DebugTuneF32, min_val, 0xC, 0x4),
    BYTES(Record_DebugTuneF32, max_val, 0x10, 0x4),
};
RECORD(DebugTuneF32, 0x14);

typedef __typeof__(enemy_debug_menu_pages[0]) Record_EnemyDebugMenuEntry;
static const PortField fields_EnemyDebugMenuEntry[] = {
    POINTERS(Record_EnemyDebugMenuEntry, label, 0x0, 0x4),
    POINTERS(Record_EnemyDebugMenuEntry, page, 0x4, 0x4),
};
RECORD(EnemyDebugMenuEntry, 0x8);

typedef __typeof__(D_00330458[0]) Record_DebugTuneS16;
static const PortField fields_DebugTuneS16[] = {
    POINTERS(Record_DebugTuneS16, label, 0x0, 0x4),
    POINTERS(Record_DebugTuneS16, value, 0x4, 0x4),
    BYTES(Record_DebugTuneS16, step, 0x8, 0x2),
    BYTES(Record_DebugTuneS16, min_val, 0xA, 0x2),
    BYTES(Record_DebugTuneS16, max_val, 0xC, 0x2),
    BYTES(Record_DebugTuneS16, pad_0E, 0xE, 0x2),
};
RECORD(DebugTuneS16, 0x10);

typedef __typeof__(se_voice_slots[0]) Record_SeVoiceSlot;
static const PortField fields_SeVoiceSlot[] = {
    BYTES(Record_SeVoiceSlot, active, 0x0, 0x1),
    BYTES(Record_SeVoiceSlot, state, 0x1, 0x1),
    BYTES(Record_SeVoiceSlot, pad_02, 0x2, 0x1),
    BYTES(Record_SeVoiceSlot, flags, 0x3, 0x1),
    POINTERS(Record_SeVoiceSlot, pos, 0x4, 0x4),
    BYTES(Record_SeVoiceSlot, range, 0x8, 0x4),
    BYTES(Record_SeVoiceSlot, sound_id, 0xC, 0x2),
    BYTES(Record_SeVoiceSlot, volume, 0xE, 0x2),
    BYTES(Record_SeVoiceSlot, local_pos, 0x10, 0xC),
    BYTES(Record_SeVoiceSlot, pad_1C, 0x1C, 0x4),
    BYTES(Record_SeVoiceSlot, pad_20, 0x20, 0x2),
    BYTES(Record_SeVoiceSlot, pad_22, 0x22, 0x2),
    BYTES(Record_SeVoiceSlot, pad_24, 0x24, 0x2),
    BYTES(Record_SeVoiceSlot, pad_26, 0x26, 0x2),
    BYTES(Record_SeVoiceSlot, timer, 0x28, 0x4),
    BYTES(Record_SeVoiceSlot, se_id, 0x2C, 0x4),
    BYTES(Record_SeVoiceSlot, playing, 0x30, 0x2),
    BYTES(Record_SeVoiceSlot, pitch, 0x32, 0x2),
    BYTES(Record_SeVoiceSlot, channel, 0x34, 0x2),
    BYTES(Record_SeVoiceSlot, note_key, 0x36, 0x2),
    BYTES(Record_SeVoiceSlot, program, 0x38, 0x2),
    BYTES(Record_SeVoiceSlot, pan, 0x3A, 0x2),
    BYTES(Record_SeVoiceSlot, bend, 0x3C, 0x2),
    BYTES(Record_SeVoiceSlot, pad_3E, 0x3E, 0x42),
};
RECORD(SeVoiceSlot, 0x80);

typedef __typeof__(movie_out_buffer) Record_MovieOutBuffer;
static const PortField fields_MovieOutBuffer[] = {
    POINTERS(Record_MovieOutBuffer, data, 0x0, 0x4),
    POINTERS(Record_MovieOutBuffer, tag, 0x4, 0x4),
    BYTES(Record_MovieOutBuffer, write, 0x8, 0x4),
    BYTES(Record_MovieOutBuffer, count, 0xC, 0x4),
    BYTES(Record_MovieOutBuffer, size, 0x10, 0x4),
};
RECORD(MovieOutBuffer, 0x14);

typedef __typeof__(movie_decoder) Record_MovieVideoDecoder;
static const PortField fields_MovieVideoDecoder[] = {
    BYTES(Record_MovieVideoDecoder, mpeg.width, 0x0, 0x4),
    BYTES(Record_MovieVideoDecoder, mpeg.height, 0x4, 0x4),
    BYTES(Record_MovieVideoDecoder, mpeg.frameCount, 0x8, 0x4),
    BYTES(Record_MovieVideoDecoder, mpeg.pad0C, 0xC, 0x4),
    BYTES(Record_MovieVideoDecoder, mpeg.pts, 0x10, 0x8),
    BYTES(Record_MovieVideoDecoder, mpeg.dts, 0x18, 0x8),
    BYTES(Record_MovieVideoDecoder, mpeg.flags, 0x20, 0x8),
    BYTES(Record_MovieVideoDecoder, mpeg.pts2nd, 0x28, 0x8),
    BYTES(Record_MovieVideoDecoder, mpeg.dts2nd, 0x30, 0x8),
    BYTES(Record_MovieVideoDecoder, mpeg.flags2nd, 0x38, 0x8),
    POINTERS(Record_MovieVideoDecoder, mpeg.sys, 0x40, 0x4),
    POINTERS(Record_MovieVideoDecoder, stream.data, 0x48, 0x4),
    POINTERS(Record_MovieVideoDecoder, stream.tags, 0x4C, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.block_count, 0x50, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.dma_start, 0x54, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.dma_count, 0x58, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.read_bytes, 0x5C, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.data_size, 0x60, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.saved, 0x64, 0x24),
    BYTES(Record_MovieVideoDecoder, stream.sema, 0x88, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.is_active, 0x8C, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.total_bytes, 0x90, 0x8),
    POINTERS(Record_MovieVideoDecoder, stream.stamps, 0x98, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.stamp_capacity, 0x9C, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.stamp_count, 0xA0, 0x4),
    BYTES(Record_MovieVideoDecoder, stream.stamp_write, 0xA4, 0x4),
    BYTES(Record_MovieVideoDecoder, state, 0xA8, 0x4),
    BYTES(Record_MovieVideoDecoder, pad_AC, 0xAC, 0x4),
    BYTES(Record_MovieVideoDecoder, dmac_handler, 0xB0, 0x4),
    BYTES(Record_MovieVideoDecoder, intc_handler, 0xB4, 0x4),
};
RECORD(MovieVideoDecoder, 0xB8);

typedef __typeof__(movie_audio) Record_MovieAudio;
static const PortField fields_MovieAudio[] = {
    BYTES(Record_MovieAudio, state, 0x0, 0x4),
    BYTES(Record_MovieAudio, header, 0x4, 0x28),
    BYTES(Record_MovieAudio, header_count, 0x2C, 0x4),
    POINTERS(Record_MovieAudio, data, 0x30, 0x4),
    BYTES(Record_MovieAudio, put, 0x34, 0x4),
    BYTES(Record_MovieAudio, count, 0x38, 0x4),
    BYTES(Record_MovieAudio, size, 0x3C, 0x4),
    BYTES(Record_MovieAudio, total_bytes, 0x40, 0x4),
    BYTES(Record_MovieAudio, iop_buffer, 0x44, 0x4),
    BYTES(Record_MovieAudio, iop_buffer_size, 0x48, 0x4),
    BYTES(Record_MovieAudio, iop_last_pos, 0x4C, 0x4),
    BYTES(Record_MovieAudio, total_bytes_sent, 0x50, 0x4),
};
RECORD(MovieAudio, 0x54);

typedef __typeof__(movie_work_buffers) Record_MovieWorkBuffers;
static const PortField fields_MovieWorkBuffers[] = {
    POINTERS(Record_MovieWorkBuffers, idle_stack, 0x0, 0x4),
    POINTERS(Record_MovieWorkBuffers, video_stack, 0x4, 0x4),
    POINTERS(Record_MovieWorkBuffers, mpeg_work, 0x8, 0x4),
    POINTERS(Record_MovieWorkBuffers, audio_buf, 0xC, 0x4),
    POINTERS(Record_MovieWorkBuffers, stream_data, 0x10, 0x4),
    POINTERS(Record_MovieWorkBuffers, stream_tags, 0x14, 0x4),
    POINTERS(Record_MovieWorkBuffers, out_data, 0x18, 0x4),
    POINTERS(Record_MovieWorkBuffers, out_tag, 0x1C, 0x4),
    POINTERS(Record_MovieWorkBuffers, stamps, 0x20, 0x4),
    BYTES(Record_MovieWorkBuffers, unk_24, 0x24, 0x4),
    POINTERS(Record_MovieWorkBuffers, read_buf, 0x28, 0x4),
};
RECORD(MovieWorkBuffers, 0x2C);

typedef __typeof__(enemy_debug_menu) Record_EnemyDebugMenu;
static const PortField fields_EnemyDebugMenu[] = {
    POINTERS(Record_EnemyDebugMenu, page, 0x0, 0x4),
    BYTES(Record_EnemyDebugMenu, initialized, 0x4, 0x4),
    BYTES(Record_EnemyDebugMenu, counter, 0x8, 0x4),
    BYTES(Record_EnemyDebugMenu, selected, 0xC, 0x4),
    BYTES(Record_EnemyDebugMenu, sub_selected, 0x10, 0x4),
};
RECORD(EnemyDebugMenu, 0x14);

typedef __typeof__(item_cd_req) Record_ItemActGCdReq;
static const PortField fields_ItemActGCdReq[] = {
    BYTES(Record_ItemActGCdReq, state, 0x0, 0x4),
    BYTES(Record_ItemActGCdReq, entry_id, 0x4, 0x4),
    POINTERS(Record_ItemActGCdReq, dst_buf, 0x8, 0x4),
};
RECORD(ItemActGCdReq, 0xC);

typedef __typeof__(script_vm_contexts[0]) Record_ScriptVm;
static const PortField fields_ScriptVm[] = {
    BYTES(Record_ScriptVm, script_id, 0x0, 0x2),
    BYTES(Record_ScriptVm, pad_02, 0x2, 0x2),
    POINTERS(Record_ScriptVm, code, 0x4, 0x4),
    POINTERS(Record_ScriptVm, target, 0x8, 0x4),
    BYTES(Record_ScriptVm, cmds, 0xC, 0xA40),
    BYTES(Record_ScriptVm, local_vars, 0xA4C, 0x200),
};
RECORD(ScriptVm, 0xC4C);

__typeof__(memory_arena_work) memory_arena_work = {0};
__typeof__(cd_archive_state) cd_archive_state = {0};
__typeof__(player_render_work) player_render_work = {0};
__typeof__(player_actor_slot) player_actor_slot = {0};
__typeof__(player_actor_data) player_actor_data = {0};
__typeof__(spell_damage_attacker_buf) spell_damage_attacker_buf = {0};
__typeof__(spell_damage_target_buf) spell_damage_target_buf = {0};
__typeof__(equipped_weapon_model) equipped_weapon_model = {0};
__typeof__(D_002044E0) D_002044E0 = {0};
__typeof__(static_clip_bones[0]) static_clip_bones[32] = {0};
__typeof__(D_002059F0) D_002059F0 = {0};
__typeof__(D_002103B0) D_002103B0 = {0};
__typeof__(item_drops[0]) item_drops[128] = {0};
__typeof__(item_drop_models[0]) item_drop_models[128] = {0};
__typeof__(memory_work_buf_primary[0]) memory_work_buf_primary[512] = {0};
__typeof__(entity_model_slots[0]) entity_model_slots[256] = {0};
__typeof__(active_actor_slots[0]) active_actor_slots[256] = {0};
__typeof__(menu_spell_slots[0]) menu_spell_slots[512] = {0};
__typeof__(actor_debug_menu[0]) actor_debug_menu[5] = {0};
__typeof__(D_0032FB98[0]) D_0032FB98[6] = {0};
__typeof__(entity_tuner_fields[0]) entity_tuner_fields[11] = {0};
__typeof__(enemy_debug_menu_pages[0]) enemy_debug_menu_pages[9] = {0};
__typeof__(D_00330458[0]) D_00330458[7] = {0};
__typeof__(D_003304C8[0]) D_003304C8[19] = {0};
__typeof__(enemy_debug_body_lines[0]) enemy_debug_body_lines[4] = {0};
__typeof__(D_00330638[0]) D_00330638[2] = {0};
__typeof__(D_00330660[0]) D_00330660[6] = {0};
__typeof__(se_voice_slots[0]) se_voice_slots[64] = {0};
__typeof__(movie_out_buffer) movie_out_buffer = {0};
__typeof__(movie_decoder) movie_decoder = {0};
__typeof__(movie_audio) movie_audio = {0};
__typeof__(movie_work_buffers) movie_work_buffers = {0};
__typeof__(enemy_debug_menu) enemy_debug_menu = {0};
__typeof__(item_cd_req) item_cd_req = {0};
__typeof__(script_vm_contexts[0]) script_vm_contexts[24] = {0};

/* names the C has for places inside them */
PORT_ALIASES_BEGIN
PORT_ALIAS(D_001F6BB0, cd_archive_state, offsetof(Record_CdArchiveState, read_mode))
PORT_ALIAS(player_combat_flag, player_render_work, offsetof(Record_PlayerRenderWork, swings_left))
PORT_ALIAS(D_001FF46C, player_render_work, offsetof(Record_PlayerRenderWork, radius))
PORT_ALIAS(D_001FF470, player_render_work, offsetof(Record_PlayerRenderWork, height))
PORT_ALIAS(player_eye_height_offset, player_render_work, offsetof(Record_PlayerRenderWork, eye_height_offset))
PORT_ALIAS(player_tilt_angle, player_render_work, offsetof(Record_PlayerRenderWork, floor_height))
PORT_ALIAS(D_002103C0, D_002103B0, offsetof(Record_ItemTexState, vars))
PORT_ALIAS(se_voice_scratch_slot, se_voice_slots, 0 + 63 * sizeof(Record_SeVoiceSlot))
PORT_ALIASES_END
