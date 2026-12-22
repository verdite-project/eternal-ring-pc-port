/* Written by tools/game_data.py: do not edit. Names, addresses and layouts only; the values come from the disc.

   What the loader (port/data/game_data.c) works from. */
#include "../game_data_tables.h"

#define FUNCTION(address, name) void name(void);
#include "functions.inc"
#undef FUNCTION

static const PortFunction functions[] = {
#define FUNCTION(address, name) {address, name},
#include "functions.inc"
#undef FUNCTION
};

extern unsigned char memory_arena_work[];
extern unsigned char cd_archive_state[];
extern unsigned char player_render_work[];
extern unsigned char player_actor_slot[];
extern unsigned char player_actor_data[];
extern unsigned char spell_damage_attacker_buf[];
extern unsigned char spell_damage_target_buf[];
extern unsigned char stage_shadow_receivers[];
extern unsigned char actor_shadow_casters[];
extern unsigned char equipped_weapon_model[];
extern unsigned char D_002044E0[];
extern unsigned char static_clip_bones[];
extern unsigned char D_002059F0[];
extern unsigned char D_002103B0[];
extern unsigned char item_drops[];
extern unsigned char item_drop_models[];
extern unsigned char memory_work_buf_primary[];
extern unsigned char entity_model_slots[];
extern unsigned char active_actor_slots[];
extern unsigned char menu_spell_slots[];
extern unsigned char model_slot_callbacks[];
extern unsigned char stage_frame_backup_hooks[];
extern unsigned char stage_init_table[];
extern unsigned char stage_update_table[];
extern unsigned char stage_draw_table[];
extern unsigned char actor_step_modes[];
extern unsigned char actor_debug_menu[];
extern unsigned char D_0032FB98[];
extern unsigned char entity_tuner_fields[];
extern unsigned char entity_start_steps[];
extern unsigned char D_00330208[];
extern unsigned char D_00330218[];
extern unsigned char D_00330228[];
extern unsigned char enemy_debug_menu_pages[];
extern unsigned char D_00330458[];
extern unsigned char D_003304C8[];
extern unsigned char enemy_debug_body_lines[];
extern unsigned char D_00330638[];
extern unsigned char D_00330660[];
extern unsigned char D_003306D8[];
extern unsigned char D_003306E8[];
extern unsigned char D_003306F8[];
extern unsigned char D_00330738[];
extern unsigned char D_00330830[];
extern unsigned char D_00330928[];
extern unsigned char D_00330938[];
extern unsigned char se_voice_slots[];
extern unsigned char magic_level_labels[];
extern unsigned char ring_menu_state_handlers[];
extern unsigned char D_00349640[];
extern unsigned char D_00349680[];
extern unsigned char spell_actor_hit_tests[];
extern unsigned char D_0034BB30[];
extern unsigned char spell_update_handlers[];
extern unsigned char effect_spell_state_funcs[];
extern unsigned char D_0034C0E0[];
extern unsigned char D_0034C0F0[];
extern unsigned char D_0034C100[];
extern unsigned char D_0034C110[];
extern unsigned char D_0034C120[];
extern unsigned char cluster_spell_bursts[];
extern unsigned char burst_orb_spell_bursts[];
extern unsigned char D_0034C150[];
extern unsigned char D_0034C168[];
extern unsigned char D_0034C170[];
extern unsigned char D_0034C180[];
extern unsigned char D_0034C190[];
extern unsigned char D_0034C1A0[];
extern unsigned char D_0034C1A8[];
extern unsigned char D_0034C1B8[];
extern unsigned char D_0034C1C0[];
extern unsigned char D_0034C1D0[];
extern unsigned char D_0034C1D8[];
extern unsigned char D_0034C1E8[];
extern unsigned char D_0034C1F8[];
extern unsigned char D_0034C208[];
extern unsigned char D_0034C218[];
extern unsigned char D_0034C228[];
extern unsigned char D_0034C230[];
extern unsigned char D_0034C238[];
extern unsigned char D_0034C250[];
extern unsigned char D_0034C268[];
extern unsigned char D_0034C278[];
extern unsigned char D_0034C290[];
extern unsigned char D_0034C2A0[];
extern unsigned char D_0034C2B0[];
extern unsigned char D_0034C2C0[];
extern unsigned char D_0034C2C8[];
extern unsigned char D_0034C2D8[];
extern unsigned char D_0034C2F0[];
extern unsigned char D_0034C300[];
extern unsigned char spell_target_actors[];
extern unsigned char D_0034C720[];
extern unsigned char D_0034C730[];
extern unsigned char D_0034C740[];
extern unsigned char D_0034C750[];
extern unsigned char D_0034C760[];
extern unsigned char D_0034C778[];
extern unsigned char D_0034C788[];
extern unsigned char D_0034C790[];
extern unsigned char D_0034C7A0[];
extern unsigned char D_0034C7A8[];
extern unsigned char D_0034C7B8[];
extern unsigned char D_0034C810[];
extern unsigned char D_0034C820[];
extern unsigned char D_0034C830[];
extern unsigned char D_0034C838[];
extern unsigned char D_0034C848[];
extern unsigned char D_0034C850[];
extern unsigned char D_0034CA10[];
extern unsigned char script_var_tables[];
extern unsigned char D_0034CCA0[];
extern unsigned char D_0034CE30[];
extern unsigned char movie_out_buffer[];
extern unsigned char movie_decoder[];
extern unsigned char movie_audio[];
extern unsigned char movie_work_buffers[];
extern unsigned char debug_tune_mask[];
extern unsigned char memory_arena[];
extern unsigned char equipped_model_buf[];
extern unsigned char tex_table_base_ptr[];
extern unsigned char memory_sub_cursor[];
extern unsigned char memory_pool_base[];
extern unsigned char common_archive_ptr[];
extern unsigned char memory_main_pool_addr[];
extern unsigned char tex_preload_cursor[];
extern unsigned char tex_preload_limit[];
extern unsigned char stage_asset_buf_a[];
extern unsigned char stage_asset_buf_b[];
extern unsigned char stage_asset_buf_c[];
extern unsigned char stage_model_slots[];
extern unsigned char stage_prop_model_slots[];
extern unsigned char stage_actor_model_slots[];
extern unsigned char stage_item_model_slots[];
extern unsigned char stage_linked_model_slots[];
extern unsigned char stage_actor_linked_slots[];
extern unsigned char weapon_trail_frames[];
extern unsigned char item_info_table[];
extern unsigned char actor_data_table[];
extern unsigned char menu_particle_pool[];
extern unsigned char spell_entry_table[];
extern unsigned char spell_def_table[];
extern unsigned char magic_info_table[];
extern unsigned char ring_info_table[];
extern unsigned char stage_control[];
extern unsigned char gif_packet_bufs[];
extern unsigned char script_vm_current[];
extern unsigned char bgm_driver_state[];
extern unsigned char bgm_pack_header[];
extern unsigned char bgm_driver_state_alt[];
extern unsigned char se_voice_scratch_ptr[];
extern unsigned char ring_menu_buffer[];
extern unsigned char ring_menu_list_entries[];
extern unsigned char ui_image_data[];
extern unsigned char item_tex_state[];
extern unsigned char item_font_map[];
extern unsigned char item_font_data[];
extern unsigned char D_0035C550[];
extern unsigned char D_01ADCD30[];
extern unsigned char collision_actor_list[];
extern unsigned char wyvern_bone_lengths[];
extern unsigned char enemy_debug_menu[];
extern unsigned char ui_image_headers[];
extern unsigned char ring_owned_bits[];
extern unsigned char forge_orb_slots[];
extern unsigned char item_cd_req[];
extern unsigned char script_vm_contexts[];

extern const PortRecord port_record_MemoryArena;
extern const PortRecord port_record_CdArchiveState;
extern const PortRecord port_record_PlayerRenderWork;
extern const PortRecord port_record_ActorCtrl;
extern const PortRecord port_record_ModelInstance;
extern const PortRecord port_record_DamageTarget;
extern const PortRecord port_record_AnimBank;
extern const PortRecord port_record_Bone;
extern const PortRecord port_record_ItemTexState;
extern const PortRecord port_record_ItemDrop;
extern const PortRecord port_record_Particle;
extern const PortRecord port_record_Spell;
extern const PortRecord port_record_ActorDebugMenuEntry;
extern const PortRecord port_record_DebugTuneS32;
extern const PortRecord port_record_DebugTuneF32;
extern const PortRecord port_record_EnemyDebugMenuEntry;
extern const PortRecord port_record_DebugTuneS16;
extern const PortRecord port_record_SeVoiceSlot;
extern const PortRecord port_record_MovieOutBuffer;
extern const PortRecord port_record_MovieVideoDecoder;
extern const PortRecord port_record_MovieAudio;
extern const PortRecord port_record_MovieWorkBuffers;
extern const PortRecord port_record_EnemyDebugMenu;
extern const PortRecord port_record_ItemActGCdReq;
extern const PortRecord port_record_ScriptVm;

/* everything that is not at its place in the image, by address */
static const PortRegion regions[] = {
    {0x001F6AF0, 0x4C, PORT_REGION_RECORDS, memory_arena_work, &port_record_MemoryArena, "memory_arena_work"},
    {0x001F6B90, 0x34, PORT_REGION_RECORDS, cd_archive_state, &port_record_CdArchiveState, "cd_archive_state"},
    {0x001FF390, 0x200, PORT_REGION_RECORDS, player_render_work, &port_record_PlayerRenderWork, "player_render_work"},
    {0x001FF590, 0x180, PORT_REGION_RECORDS, player_actor_slot, &port_record_ActorCtrl, "player_actor_slot"},
    {0x001FF710, 0x180, PORT_REGION_RECORDS, player_actor_data, &port_record_ModelInstance, "player_actor_data"},
    {0x002029D0, 0x14, PORT_REGION_RECORDS, spell_damage_attacker_buf, &port_record_DamageTarget, "spell_damage_attacker_buf"},
    {0x00202A50, 0x14, PORT_REGION_RECORDS, spell_damage_target_buf, &port_record_DamageTarget, "spell_damage_target_buf"},
    {0x00202F60, 0x1000, PORT_REGION_POINTERS, stage_shadow_receivers, 0, "stage_shadow_receivers"},
    {0x00203F60, 0x400, PORT_REGION_POINTERS, actor_shadow_casters, 0, "actor_shadow_casters"},
    {0x00204360, 0x180, PORT_REGION_RECORDS, equipped_weapon_model, &port_record_ModelInstance, "equipped_weapon_model"},
    {0x002044E0, 0x110, PORT_REGION_RECORDS, D_002044E0, &port_record_AnimBank, "D_002044E0"},
    {0x002045F0, 0x1400, PORT_REGION_RECORDS, static_clip_bones, &port_record_Bone, "static_clip_bones"},
    {0x002059F0, 0x180, PORT_REGION_RECORDS, D_002059F0, &port_record_ModelInstance, "D_002059F0"},
    {0x002103B0, 0x800, PORT_REGION_RECORDS, D_002103B0, &port_record_ItemTexState, "D_002103B0"},
    {0x00210F30, 0x1800, PORT_REGION_RECORDS, item_drops, &port_record_ItemDrop, "item_drops"},
    {0x00212730, 0xC000, PORT_REGION_RECORDS, item_drop_models, &port_record_ModelInstance, "item_drop_models"},
    {0x0021E880, 0x12000, PORT_REGION_RECORDS, memory_work_buf_primary, &port_record_Particle, "memory_work_buf_primary"},
    {0x00230880, 0x18000, PORT_REGION_RECORDS, entity_model_slots, &port_record_ModelInstance, "entity_model_slots"},
    {0x002488C0, 0x18000, PORT_REGION_RECORDS, active_actor_slots, &port_record_ActorCtrl, "active_actor_slots"},
    {0x002608C0, 0x14000, PORT_REGION_RECORDS, menu_spell_slots, &port_record_Spell, "menu_spell_slots"},
    {0x0032EC70, 0x40, PORT_REGION_POINTERS, model_slot_callbacks, 0, "model_slot_callbacks"},
    {0x0032ECB0, 0x190, PORT_REGION_POINTERS, stage_frame_backup_hooks, 0, "stage_frame_backup_hooks"},
    {0x0032F080, 0x190, PORT_REGION_POINTERS, stage_init_table, 0, "stage_init_table"},
    {0x0032F210, 0x190, PORT_REGION_POINTERS, stage_update_table, 0, "stage_update_table"},
    {0x0032F3A0, 0x190, PORT_REGION_POINTERS, stage_draw_table, 0, "stage_draw_table"},
    {0x0032F550, 0x8, PORT_REGION_POINTERS, actor_step_modes, 0, "actor_step_modes"},
    {0x0032FB70, 0x28, PORT_REGION_RECORDS, actor_debug_menu, &port_record_ActorDebugMenuEntry, "actor_debug_menu"},
    {0x0032FB98, 0x78, PORT_REGION_RECORDS, D_0032FB98, &port_record_DebugTuneS32, "D_0032FB98"},
    {0x0032FC10, 0xDC, PORT_REGION_RECORDS, entity_tuner_fields, &port_record_DebugTuneF32, "entity_tuner_fields"},
    {0x00330080, 0x110, PORT_REGION_POINTERS, entity_start_steps, 0, "entity_start_steps"},
    {0x00330208, 0x10, PORT_REGION_BYTES, D_00330208, 0, "D_00330208"},
    {0x00330218, 0x10, PORT_REGION_BYTES, D_00330218, 0, "D_00330218"},
    {0x00330228, 0x10, PORT_REGION_BYTES, D_00330228, 0, "D_00330228"},
    {0x00330410, 0x48, PORT_REGION_RECORDS, enemy_debug_menu_pages, &port_record_EnemyDebugMenuEntry, "enemy_debug_menu_pages"},
    {0x00330458, 0x70, PORT_REGION_RECORDS, D_00330458, &port_record_DebugTuneS16, "D_00330458"},
    {0x003304C8, 0x130, PORT_REGION_RECORDS, D_003304C8, &port_record_DebugTuneS16, "D_003304C8"},
    {0x003305F8, 0x40, PORT_REGION_RECORDS, enemy_debug_body_lines, &port_record_DebugTuneS16, "enemy_debug_body_lines"},
    {0x00330638, 0x28, PORT_REGION_RECORDS, D_00330638, &port_record_DebugTuneF32, "D_00330638"},
    {0x00330660, 0x78, PORT_REGION_RECORDS, D_00330660, &port_record_DebugTuneF32, "D_00330660"},
    {0x003306D8, 0x10, PORT_REGION_POINTERS, D_003306D8, 0, "D_003306D8"},
    {0x003306E8, 0x10, PORT_REGION_POINTERS, D_003306E8, 0, "D_003306E8"},
    {0x003306F8, 0x40, PORT_REGION_BYTES, D_003306F8, 0, "D_003306F8"},
    {0x00330738, 0xF8, PORT_REGION_POINTERS, D_00330738, 0, "D_00330738"},
    {0x00330830, 0xF8, PORT_REGION_POINTERS, D_00330830, 0, "D_00330830"},
    {0x00330928, 0x10, PORT_REGION_POINTERS, D_00330928, 0, "D_00330928"},
    {0x00330938, 0x8, PORT_REGION_POINTERS, D_00330938, 0, "D_00330938"},
    {0x003409E0, 0x2000, PORT_REGION_RECORDS, se_voice_slots, &port_record_SeVoiceSlot, "se_voice_slots"},
    {0x00342E38, 0x30, PORT_REGION_BYTES, magic_level_labels, 0, "magic_level_labels"},
    {0x00348340, 0x200, PORT_REGION_POINTERS, ring_menu_state_handlers, 0, "ring_menu_state_handlers"},
    {0x00349640, 0x40, PORT_REGION_POINTERS, D_00349640, 0, "D_00349640"},
    {0x00349680, 0x40, PORT_REGION_POINTERS, D_00349680, 0, "D_00349680"},
    {0x0034BB20, 0x10, PORT_REGION_POINTERS, spell_actor_hit_tests, 0, "spell_actor_hit_tests"},
    {0x0034BB30, 0x238, PORT_REGION_POINTERS, D_0034BB30, 0, "D_0034BB30"},
    {0x0034BD68, 0x238, PORT_REGION_POINTERS, spell_update_handlers, 0, "spell_update_handlers"},
    {0x0034BFA0, 0x10, PORT_REGION_POINTERS, effect_spell_state_funcs, 0, "effect_spell_state_funcs"},
    {0x0034C0E0, 0x10, PORT_REGION_POINTERS, D_0034C0E0, 0, "D_0034C0E0"},
    {0x0034C0F0, 0x10, PORT_REGION_POINTERS, D_0034C0F0, 0, "D_0034C0F0"},
    {0x0034C100, 0x10, PORT_REGION_POINTERS, D_0034C100, 0, "D_0034C100"},
    {0x0034C110, 0x10, PORT_REGION_POINTERS, D_0034C110, 0, "D_0034C110"},
    {0x0034C120, 0x10, PORT_REGION_POINTERS, D_0034C120, 0, "D_0034C120"},
    {0x0034C130, 0x10, PORT_REGION_POINTERS, cluster_spell_bursts, 0, "cluster_spell_bursts"},
    {0x0034C140, 0x10, PORT_REGION_POINTERS, burst_orb_spell_bursts, 0, "burst_orb_spell_bursts"},
    {0x0034C150, 0x18, PORT_REGION_POINTERS, D_0034C150, 0, "D_0034C150"},
    {0x0034C168, 0x8, PORT_REGION_POINTERS, D_0034C168, 0, "D_0034C168"},
    {0x0034C170, 0x10, PORT_REGION_POINTERS, D_0034C170, 0, "D_0034C170"},
    {0x0034C180, 0x10, PORT_REGION_POINTERS, D_0034C180, 0, "D_0034C180"},
    {0x0034C190, 0x10, PORT_REGION_POINTERS, D_0034C190, 0, "D_0034C190"},
    {0x0034C1A0, 0x8, PORT_REGION_POINTERS, D_0034C1A0, 0, "D_0034C1A0"},
    {0x0034C1A8, 0x10, PORT_REGION_POINTERS, D_0034C1A8, 0, "D_0034C1A8"},
    {0x0034C1B8, 0x8, PORT_REGION_POINTERS, D_0034C1B8, 0, "D_0034C1B8"},
    {0x0034C1C0, 0x10, PORT_REGION_POINTERS, D_0034C1C0, 0, "D_0034C1C0"},
    {0x0034C1D0, 0x8, PORT_REGION_POINTERS, D_0034C1D0, 0, "D_0034C1D0"},
    {0x0034C1D8, 0x10, PORT_REGION_POINTERS, D_0034C1D8, 0, "D_0034C1D8"},
    {0x0034C1E8, 0x10, PORT_REGION_POINTERS, D_0034C1E8, 0, "D_0034C1E8"},
    {0x0034C1F8, 0x10, PORT_REGION_POINTERS, D_0034C1F8, 0, "D_0034C1F8"},
    {0x0034C208, 0x10, PORT_REGION_POINTERS, D_0034C208, 0, "D_0034C208"},
    {0x0034C218, 0x10, PORT_REGION_POINTERS, D_0034C218, 0, "D_0034C218"},
    {0x0034C228, 0x8, PORT_REGION_POINTERS, D_0034C228, 0, "D_0034C228"},
    {0x0034C230, 0x8, PORT_REGION_POINTERS, D_0034C230, 0, "D_0034C230"},
    {0x0034C238, 0x18, PORT_REGION_POINTERS, D_0034C238, 0, "D_0034C238"},
    {0x0034C250, 0x18, PORT_REGION_POINTERS, D_0034C250, 0, "D_0034C250"},
    {0x0034C268, 0x10, PORT_REGION_POINTERS, D_0034C268, 0, "D_0034C268"},
    {0x0034C278, 0x18, PORT_REGION_POINTERS, D_0034C278, 0, "D_0034C278"},
    {0x0034C290, 0x10, PORT_REGION_POINTERS, D_0034C290, 0, "D_0034C290"},
    {0x0034C2A0, 0x10, PORT_REGION_POINTERS, D_0034C2A0, 0, "D_0034C2A0"},
    {0x0034C2B0, 0x10, PORT_REGION_POINTERS, D_0034C2B0, 0, "D_0034C2B0"},
    {0x0034C2C0, 0x8, PORT_REGION_POINTERS, D_0034C2C0, 0, "D_0034C2C0"},
    {0x0034C2C8, 0x10, PORT_REGION_POINTERS, D_0034C2C8, 0, "D_0034C2C8"},
    {0x0034C2D8, 0x18, PORT_REGION_POINTERS, D_0034C2D8, 0, "D_0034C2D8"},
    {0x0034C2F0, 0x10, PORT_REGION_POINTERS, D_0034C2F0, 0, "D_0034C2F0"},
    {0x0034C300, 0x10, PORT_REGION_POINTERS, D_0034C300, 0, "D_0034C300"},
    {0x0034C320, 0x400, PORT_REGION_POINTERS, spell_target_actors, 0, "spell_target_actors"},
    {0x0034C720, 0x10, PORT_REGION_POINTERS, D_0034C720, 0, "D_0034C720"},
    {0x0034C730, 0x10, PORT_REGION_POINTERS, D_0034C730, 0, "D_0034C730"},
    {0x0034C740, 0x10, PORT_REGION_POINTERS, D_0034C740, 0, "D_0034C740"},
    {0x0034C750, 0x10, PORT_REGION_POINTERS, D_0034C750, 0, "D_0034C750"},
    {0x0034C760, 0x18, PORT_REGION_POINTERS, D_0034C760, 0, "D_0034C760"},
    {0x0034C778, 0x10, PORT_REGION_POINTERS, D_0034C778, 0, "D_0034C778"},
    {0x0034C788, 0x8, PORT_REGION_POINTERS, D_0034C788, 0, "D_0034C788"},
    {0x0034C790, 0x10, PORT_REGION_POINTERS, D_0034C790, 0, "D_0034C790"},
    {0x0034C7A0, 0x8, PORT_REGION_POINTERS, D_0034C7A0, 0, "D_0034C7A0"},
    {0x0034C7A8, 0x10, PORT_REGION_POINTERS, D_0034C7A8, 0, "D_0034C7A8"},
    {0x0034C7B8, 0x18, PORT_REGION_POINTERS, D_0034C7B8, 0, "D_0034C7B8"},
    {0x0034C810, 0x10, PORT_REGION_POINTERS, D_0034C810, 0, "D_0034C810"},
    {0x0034C820, 0x10, PORT_REGION_POINTERS, D_0034C820, 0, "D_0034C820"},
    {0x0034C830, 0x8, PORT_REGION_POINTERS, D_0034C830, 0, "D_0034C830"},
    {0x0034C838, 0x10, PORT_REGION_POINTERS, D_0034C838, 0, "D_0034C838"},
    {0x0034C848, 0x8, PORT_REGION_POINTERS, D_0034C848, 0, "D_0034C848"},
    {0x0034C850, 0x10, PORT_REGION_POINTERS, D_0034C850, 0, "D_0034C850"},
    {0x0034CA10, 0x190, PORT_REGION_POINTERS, D_0034CA10, 0, "D_0034CA10"},
    {0x0034CBA0, 0x100, PORT_REGION_POINTERS, script_var_tables, 0, "script_var_tables"},
    {0x0034CCA0, 0x190, PORT_REGION_POINTERS, D_0034CCA0, 0, "D_0034CCA0"},
    {0x0034CE30, 0x190, PORT_REGION_POINTERS, D_0034CE30, 0, "D_0034CE30"},
    {0x0034D008, 0x14, PORT_REGION_RECORDS, movie_out_buffer, &port_record_MovieOutBuffer, "movie_out_buffer"},
    {0x0034D068, 0xB8, PORT_REGION_RECORDS, movie_decoder, &port_record_MovieVideoDecoder, "movie_decoder"},
    {0x0034D120, 0x54, PORT_REGION_RECORDS, movie_audio, &port_record_MovieAudio, "movie_audio"},
    {0x0034D188, 0x2C, PORT_REGION_RECORDS, movie_work_buffers, &port_record_MovieWorkBuffers, "movie_work_buffers"},
    {0x0034D1B8, 0x10, PORT_REGION_BYTES, debug_tune_mask, 0, "debug_tune_mask"},
    {0x0035B848, 0x4, PORT_REGION_POINTERS, memory_arena, 0, "memory_arena"},
    {0x0035B864, 0x4, PORT_REGION_POINTERS, equipped_model_buf, 0, "equipped_model_buf"},
    {0x0035B868, 0x4, PORT_REGION_POINTERS, tex_table_base_ptr, 0, "tex_table_base_ptr"},
    {0x0035B86C, 0x4, PORT_REGION_POINTERS, memory_sub_cursor, 0, "memory_sub_cursor"},
    {0x0035B870, 0x4, PORT_REGION_POINTERS, memory_pool_base, 0, "memory_pool_base"},
    {0x0035B874, 0x4, PORT_REGION_POINTERS, common_archive_ptr, 0, "common_archive_ptr"},
    {0x0035B878, 0x4, PORT_REGION_POINTERS, memory_main_pool_addr, 0, "memory_main_pool_addr"},
    {0x0035B87C, 0x4, PORT_REGION_POINTERS, tex_preload_cursor, 0, "tex_preload_cursor"},
    {0x0035B880, 0x4, PORT_REGION_POINTERS, tex_preload_limit, 0, "tex_preload_limit"},
    {0x0035B884, 0x4, PORT_REGION_POINTERS, stage_asset_buf_a, 0, "stage_asset_buf_a"},
    {0x0035B888, 0x4, PORT_REGION_POINTERS, stage_asset_buf_b, 0, "stage_asset_buf_b"},
    {0x0035B88C, 0x4, PORT_REGION_POINTERS, stage_asset_buf_c, 0, "stage_asset_buf_c"},
    {0x0035B8A0, 0x4, PORT_REGION_POINTERS, stage_model_slots, 0, "stage_model_slots"},
    {0x0035B8A4, 0x4, PORT_REGION_POINTERS, stage_prop_model_slots, 0, "stage_prop_model_slots"},
    {0x0035B8A8, 0x4, PORT_REGION_POINTERS, stage_actor_model_slots, 0, "stage_actor_model_slots"},
    {0x0035B8AC, 0x4, PORT_REGION_POINTERS, stage_item_model_slots, 0, "stage_item_model_slots"},
    {0x0035B8B8, 0x4, PORT_REGION_POINTERS, stage_linked_model_slots, 0, "stage_linked_model_slots"},
    {0x0035B8C0, 0x4, PORT_REGION_POINTERS, stage_actor_linked_slots, 0, "stage_actor_linked_slots"},
    {0x0035B8CC, 0x4, PORT_REGION_POINTERS, weapon_trail_frames, 0, "weapon_trail_frames"},
    {0x0035B8D0, 0x4, PORT_REGION_POINTERS, item_info_table, 0, "item_info_table"},
    {0x0035B8D4, 0x4, PORT_REGION_POINTERS, actor_data_table, 0, "actor_data_table"},
    {0x0035B8D8, 0x4, PORT_REGION_POINTERS, menu_particle_pool, 0, "menu_particle_pool"},
    {0x0035B8DC, 0x4, PORT_REGION_POINTERS, spell_entry_table, 0, "spell_entry_table"},
    {0x0035B8E0, 0x4, PORT_REGION_POINTERS, spell_def_table, 0, "spell_def_table"},
    {0x0035B8E8, 0x4, PORT_REGION_POINTERS, magic_info_table, 0, "magic_info_table"},
    {0x0035B8EC, 0x4, PORT_REGION_POINTERS, ring_info_table, 0, "ring_info_table"},
    {0x0035B8F0, 0x4, PORT_REGION_POINTERS, stage_control, 0, "stage_control"},
    {0x0035B920, 0x8, PORT_REGION_POINTERS, gif_packet_bufs, 0, "gif_packet_bufs"},
    {0x0035C380, 0x4, PORT_REGION_POINTERS, script_vm_current, 0, "script_vm_current"},
    {0x0035C4A8, 0x4, PORT_REGION_POINTERS, bgm_driver_state, 0, "bgm_driver_state"},
    {0x0035C4AC, 0x4, PORT_REGION_POINTERS, bgm_pack_header, 0, "bgm_pack_header"},
    {0x0035C4C0, 0x4, PORT_REGION_POINTERS, bgm_driver_state_alt, 0, "bgm_driver_state_alt"},
    {0x0035C4C4, 0x4, PORT_REGION_POINTERS, se_voice_scratch_ptr, 0, "se_voice_scratch_ptr"},
    {0x0035C4E4, 0x4, PORT_REGION_POINTERS, ring_menu_buffer, 0, "ring_menu_buffer"},
    {0x0035C4EC, 0x4, PORT_REGION_POINTERS, ring_menu_list_entries, 0, "ring_menu_list_entries"},
    {0x0035C500, 0x4, PORT_REGION_POINTERS, ui_image_data, 0, "ui_image_data"},
    {0x0035C518, 0x4, PORT_REGION_POINTERS, item_tex_state, 0, "item_tex_state"},
    {0x0035C530, 0x4, PORT_REGION_POINTERS, item_font_map, 0, "item_font_map"},
    {0x0035C540, 0x4, PORT_REGION_POINTERS, item_font_data, 0, "item_font_data"},
    {0x0035C550, 0x4, PORT_REGION_POINTERS, D_0035C550, 0, "D_0035C550"},
    {0x01ADCD30, 0x800, PORT_REGION_POINTERS, D_01ADCD30, 0, "D_01ADCD30"},
    {0x01ADDE60, 0x400, PORT_REGION_POINTERS, collision_actor_list, 0, "collision_actor_list"},
    {0x01ADE598, 0x1C, PORT_REGION_BYTES, wyvern_bone_lengths, 0, "wyvern_bone_lengths"},
    {0x01ADE5B8, 0x14, PORT_REGION_RECORDS, enemy_debug_menu, &port_record_EnemyDebugMenu, "enemy_debug_menu"},
    {0x01ADE610, 0x200, PORT_REGION_POINTERS, ui_image_headers, 0, "ui_image_headers"},
    {0x01ADE968, 0x10, PORT_REGION_BYTES, ring_owned_bits, 0, "ring_owned_bits"},
    {0x01ADE978, 0x18, PORT_REGION_POINTERS, forge_orb_slots, 0, "forge_orb_slots"},
    {0x01ADED90, 0xC, PORT_REGION_RECORDS, item_cd_req, &port_record_ItemActGCdReq, "item_cd_req"},
    {0x01B1F2B0, 0x12720, PORT_REGION_RECORDS, script_vm_contexts, &port_record_ScriptVm, "script_vm_contexts"},
};

/* the C's own variables: their bytes in the image are not used */
static const PortOwned owned[] = {
    {0x0034D1D0, 0x40, "text_log_font_palette"},
    {0x0034D210, 0x4000, "text_log_font"},
    {0x00354140, 0x10, "model_strip_default_color"},
    {0x003543D0, 0x10, "D_003543D0"},
    {0x003543E0, 0x10, "D_003543E0"},
    {0x00354D70, 0x10, "particle_default_color"},
    {0x00354D80, 0x10, "particle_default_scale"},
    {0x0035BAC8, 0x4, "patrol_boss_charge_start_speed"},
    {0x0035BACC, 0x4, "patrol_boss_charge_accel"},
    {0x0035BAD0, 0x4, "patrol_boss_charge_max_speed"},
    {0x0035BAD4, 0x4, "patrol_boss_advance_start_speed"},
    {0x0035BAD8, 0x4, "patrol_boss_advance_accel"},
    {0x0035BADC, 0x4, "patrol_boss_advance_max_speed"},
    {0x0035BAE0, 0x4, "patrol_boss_max_turn_deg"},
    {0x0035BAE4, 0x4, "patrol_boss_tracking_rate"},
    {0x0035C03C, 0x4, "orb_child_speed"},
    {0x0035C040, 0x4, "orb_child_max_speed"},
    {0x0035C044, 0x4, "orb_child_turn_min_frames"},
    {0x0035C048, 0x4, "orb_child_turn_max_frames"},
    {0x0035C04C, 0x4, "orb_child_offset_min_frames"},
    {0x0035C050, 0x4, "orb_child_offset_max_frames"},
    {0x0035C054, 0x4, "orb_child_pursuit_turn_rate"},
    {0x0035C058, 0x4, "orb_child_aim_turn_rate"},
    {0x0035C05C, 0x4, "orb_child_pursuit_min_frames"},
    {0x0035C060, 0x4, "orb_child_pursuit_max_frames"},
    {0x0035C064, 0x4, "orb_child_cast_delay"},
    {0x0035C068, 0x4, "orb_child_brake_factor"},
    {0x0035C3DC, 0x4, "movie_idle_vblanks"},
    {0x0035C3E4, 0x4, "movie_pictures_enabled"},
    {0x0035C3E8, 0x4, "movie_picture_vblanks"},
    {0x0035C3EC, 0x4, "movie_picture_shown"},
    {0x0035C3F0, 0x4, "movie_start_field"},
    {0x0035C3F4, 0x4, "movie_path3_busy"},
};

#define COUNT(table) (sizeof(table) / sizeof((table)[0]))

extern unsigned char port_data_image[];

const PortDataTables port_game_data_tables = {
    port_data_image, 0x001F0380, 0x198B720,
    regions, COUNT(regions), functions, COUNT(functions), owned, COUNT(owned),
};
