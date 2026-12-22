/* Written by tools/game_data.py: do not edit. Names, addresses and layouts only; the values come from the disc.

   Storage for the data symbols without pointers, at the distances the PS2 had between them: the C indexes some
   of them past their end into the next. Then the few whose PS2 address is not aligned as a PC compiler expects
   of their type, and the tables of nothing but pointers, 8 bytes for each of the PS2's 4. */
#include "../asm_symbols.h"

    PORT_BSS
    .balign 128
PORT_LABEL(port_data_image) /* PS2 0x001F0380 to 0x01B7BAA0 */
PORT_LABEL(sin_cos_table)
    .skip 0x5000
PORT_LABEL(D_001F5380)
    .skip 0x400
PORT_LABEL(identity_matrix)
    .skip 0x40
PORT_LABEL(D_001F57C0)
    .skip 0x80
PORT_LABEL(zero_matrix)
    .skip 0x40
PORT_LABEL(D_001F5880)
    .skip 0x40
PORT_LABEL(entity_color_matrix)
    .skip 0x40
PORT_LABEL(actor_distant_target)
    .skip 0x10
PORT_LABEL(stage_params)
    .skip 0xC80
PORT_LABEL(pad_report)
    .skip 0x30
PORT_LABEL(pad_debug_report)
    .skip 0x28
PORT_LABEL(game_clock_state)
    .skip 0x84
PORT_LABEL(D_001F666C)
    .skip 0x594
PORT_LABEL(cd_archive_entries)
    .skip 0x8000
PORT_LABEL(mc_save_work)
    .skip 0x500
PORT_LABEL(D_001FF100)
    .skip 0x40
PORT_LABEL(D_001FF140)
    .skip 0x40
PORT_LABEL(D_001FF180)
    .skip 0x40
PORT_LABEL(D_001FF1C0)
    .skip 0x40
PORT_LABEL(world_view_matrix)
    .skip 0x40
PORT_LABEL(D_001FF240)
    .skip 0x40
PORT_LABEL(D_001FF280)
    .skip 0x40
PORT_LABEL(D_001FF2C0)
    .skip 0x40
PORT_LABEL(stage_clear_color)
    .skip 0x10
PORT_LABEL(stage_loaded_fog_vec)
    .skip 0x8
PORT_LABEL(D_001FF318)
    .skip 0x8
PORT_LABEL(stage_fog_color)
    .skip 0x10
PORT_LABEL(D_001FF330)
    .skip 0x10
PORT_LABEL(game_camera)
    .skip 0x10
PORT_LABEL(game_camera_rot)
    .skip 0x4
PORT_LABEL(D_001FF354)
    .skip 0x53C
PORT_LABEL(game_work_state)
    .skip 0x1F
PORT_LABEL(D_001FF8AF)
    .skip 0x9
PORT_LABEL(D_001FF8B8)
    .skip 0xD8
PORT_LABEL(D_001FF990)
    .skip 0x1
PORT_LABEL(script_command_overflow)
    .skip 0x1
PORT_LABEL(D_001FF992)
    .skip 0x1
PORT_LABEL(D_001FF993)
    .skip 0x1
PORT_LABEL(D_001FF994)
    .skip 0x6
PORT_LABEL(D_001FF99A)
    .skip 0x1
PORT_LABEL(D_001FF99B)
    .skip 0x8B
PORT_LABEL(D_001FFA26)
    .skip 0x7D
PORT_LABEL(D_001FFAA3)
    .skip 0x1
PORT_LABEL(D_001FFAA4)
    .skip 0x5
PORT_LABEL(D_001FFAA9)
    .skip 0x59
PORT_LABEL(D_001FFB02)
    .skip 0x2
PORT_LABEL(D_001FFB04)
    .skip 0x2
PORT_LABEL(D_001FFB06)
    .skip 0x2
PORT_LABEL(D_001FFB08)
    .skip 0x288
PORT_LABEL(stage_world_flags)
    .skip 0x2DB
PORT_LABEL(D_0020006B)
    .skip 0x1625
PORT_LABEL(stage_field_state_b)
    .skip 0x640
PORT_LABEL(stage_entity_spawn_flags)
    .skip 0xC80
PORT_LABEL(save_camera_anchor)
    .skip 0x40
PORT_LABEL(save_camera_anchor_backup)
    .skip 0x140
PORT_LABEL(craft_preview_result)
    .skip 0x30
PORT_LABEL(game_dbuff)
    .skip 0x100
PORT_LABEL(game_dbuff_clear_rgbaq)
    .skip 0x130
PORT_LABEL(game_dbuff_context2)
    .skip 0x100
PORT_LABEL(game_dbuff_context2_clear_rgbaq)
    .skip 0x2D40
PORT_LABEL(D_00205B70)
    .skip 0x800
PORT_LABEL(stage_prop_placements)
    .skip 0x5000
PORT_LABEL(stage_actor_placements)
    .skip 0x5000
PORT_LABEL(item_use_request)
    .skip 0x840
PORT_LABEL(forge_orb_storage)
    .skip 0x300
PORT_LABEL(item_used_info)
    .skip 0xD880
PORT_LABEL(ring_icon_flags)
    .skip 0x10
PORT_LABEL(item_icon_flags)
    .skip 0x80
PORT_LABEL(ring_owned_counts)
    .skip 0x80
PORT_LABEL(magic_level_table)
    .skip 0x2A040
PORT_LABEL(effect_particle_spawn)
    .skip 0x1C
PORT_LABEL(D_0024889C)
    .skip 0x4
PORT_LABEL(effect_particle_extra)
    .skip 0x2C020
PORT_LABEL(tex_slot_page_bufs)
    .skip 0x50000
PORT_LABEL(tex_slot_clut_bufs)
    .skip 0xA200
PORT_LABEL(gfx_work_buffer)
    .skip 0x20000
PORT_LABEL(model_lit_colors)
    .skip 0x20000
PORT_LABEL(ring_menu_storage)
    .skip 0x20020
PORT_LABEL(D_0032EAE0)
    .skip 0x10
PORT_LABEL(D_0032EAF0)
    .skip 0x350
PORT_LABEL(player_pressure_scales)
    .skip 0x6F0
PORT_LABEL(D_0032F530)
    .skip 0x28
PORT_LABEL(entity_target_ranges)
    .skip 0x798
PORT_LABEL(D_0032FCF0)
    .skip 0x18
PORT_LABEL(D_0032FD08)
    .skip 0x18
PORT_LABEL(combat_dodge_back)
    .skip 0x20
PORT_LABEL(combat_dodge_right)
    .skip 0x20
PORT_LABEL(combat_dodge_left)
    .skip 0x20
PORT_LABEL(arena_center_pos)
    .skip 0x10
PORT_LABEL(D_0032FD90)
    .skip 0x70
PORT_LABEL(D_0032FE00)
    .skip 0x10
PORT_LABEL(D_0032FE10)
    .skip 0x20
PORT_LABEL(D_0032FE30)
    .skip 0x28
PORT_LABEL(D_0032FE58)
    .skip 0x10
PORT_LABEL(D_0032FE68)
    .skip 0x10
PORT_LABEL(D_0032FE78)
    .skip 0x28
PORT_LABEL(D_0032FEA0)
    .skip 0x10
PORT_LABEL(D_0032FEB0)
    .skip 0x10
PORT_LABEL(D_0032FEC0)
    .skip 0x20
PORT_LABEL(D_0032FEE0)
    .skip 0x10
PORT_LABEL(D_0032FEF0)
    .skip 0x30
PORT_LABEL(D_0032FF20)
    .skip 0x10
PORT_LABEL(D_0032FF30)
    .skip 0x10
PORT_LABEL(D_0032FF40)
    .skip 0x30
PORT_LABEL(D_0032FF70)
    .skip 0x10
PORT_LABEL(D_0032FF80)
    .skip 0x10
PORT_LABEL(D_0032FF90)
    .skip 0x10
PORT_LABEL(D_0032FFA0)
    .skip 0x10
PORT_LABEL(D_0032FFB0)
    .skip 0x10
PORT_LABEL(D_0032FFC0)
    .skip 0x10
PORT_LABEL(D_0032FFD0)
    .skip 0x10
PORT_LABEL(D_0032FFE0)
    .skip 0x10
PORT_LABEL(D_0032FFF0)
    .skip 0x10
PORT_LABEL(D_00330000)
    .skip 0x50
PORT_LABEL(D_00330050)
    .skip 0x18
PORT_LABEL(D_00330068)
    .skip 0x128
PORT_LABEL(D_00330190)
    .skip 0x60
PORT_LABEL(D_003301F0)
    .skip 0x50
PORT_LABEL(D_00330240)
    .skip 0x60
PORT_LABEL(D_003302A0)
    .skip 0x10
PORT_LABEL(D_003302B0)
    .skip 0x10
PORT_LABEL(D_003302C0)
    .skip 0x20
PORT_LABEL(D_003302E0)
    .skip 0x30
PORT_LABEL(D_00330310)
    .skip 0x10
PORT_LABEL(D_00330320)
    .skip 0x10
PORT_LABEL(D_00330330)
    .skip 0x10
PORT_LABEL(D_00330340)
    .skip 0x10
PORT_LABEL(D_00330350)
    .skip 0x10
PORT_LABEL(D_00330360)
    .skip 0x10
PORT_LABEL(D_00330370)
    .skip 0x10
PORT_LABEL(D_00330380)
    .skip 0x70
PORT_LABEL(D_003303F0)
    .skip 0x550
PORT_LABEL(D_00330940)
    .skip 0x10000
PORT_LABEL(voice_stream_file)
    .skip 0x20
PORT_LABEL(bgm_driver_state_buf)
    .skip 0x2080
PORT_LABEL(elem_names)
    .skip 0x80
PORT_LABEL(ui_glyph_chars)
    .skip 0x40
PORT_LABEL(ui_text_colors)
    .skip 0x100
PORT_LABEL(ring_type_names)
    .skip 0x2E0
PORT_LABEL(effect_config_menus)
    .skip 0x1BC4
PORT_LABEL(D_00344A44)
    .skip 0x5
PORT_LABEL(D_00344A49)
    .skip 0x17
PORT_LABEL(D_00344A60)
    .skip 0x1378
PORT_LABEL(D_00345DD8)
    .skip 0xB04
PORT_LABEL(D_003468DC)
    .skip 0x864
PORT_LABEL(shop_inventory_slots)
    .skip 0x1000
PORT_LABEL(D_00348140)
    .skip 0x400
PORT_LABEL(button_config_names)
    .skip 0x100
PORT_LABEL(stage_names)
    .skip 0xC00
PORT_LABEL(area_names)
    .skip 0x480
PORT_LABEL(ring_select_bar)
    .skip 0x20
PORT_LABEL(hud_messages)
    .skip 0x2000
PORT_LABEL(message_window)
    .skip 0x8D0
PORT_LABEL(D_0034BFB0)
    .skip 0x20
PORT_LABEL(D_0034BFD0)
    .skip 0xE0
PORT_LABEL(effect_last_spawn_pos)
    .skip 0x20
PORT_LABEL(effect_camera_spawn_pos)
    .skip 0x240
PORT_LABEL(D_0034C310)
    .skip 0x4C0
PORT_LABEL(spell_color_cycle)
    .skip 0x90
PORT_LABEL(level_exp_table)
    .skip 0x760
PORT_LABEL(mc_icon_title)
    .skip 0x60
PORT_LABEL(movie_display)
    .skip 0x158
PORT_LABEL(movie_arena_bounds)
    .skip 0x55F8
PORT_LABEL(vu1_microprogram_0)
    .skip 0x710
PORT_LABEL(vu1_microprogram_1)
    .skip 0x570
PORT_LABEL(vu1_microprogram_2)
    .skip 0x4E0
PORT_LABEL(vu1_microprogram_3)
    .skip 0xAB0
PORT_LABEL(D_00354380)
    .skip 0x10
PORT_LABEL(D_00354390)
    .skip 0x10
PORT_LABEL(D_003543A0)
    .skip 0x10
PORT_LABEL(D_003543B0)
    .skip 0x10
PORT_LABEL(D_003543C0)
    .skip 0x6D0
PORT_LABEL(D_00354A90)
    .skip 0x300
PORT_LABEL(D_00354D90)
    .skip 0x10
PORT_LABEL(D_00354DA0)
    .skip 0x10
PORT_LABEL(D_00354DB0)
    .skip 0x20
PORT_LABEL(D_00354DD0)
    .skip 0xBE0
PORT_LABEL(D_003559B0)
    .skip 0xA0
PORT_LABEL(D_00355A50)
    .skip 0x180
PORT_LABEL(effect_scale_one_vec4)
    .skip 0x10
PORT_LABEL(effect_color_128_vec4)
    .skip 0x10
PORT_LABEL(D_00355BF0)
    .skip 0x40
PORT_LABEL(D_00355C30)
    .skip 0x30
PORT_LABEL(D_00355C60)
    .skip 0x10
PORT_LABEL(D_00355C70)
    .skip 0x10
PORT_LABEL(D_00355C80)
    .skip 0x30
PORT_LABEL(lob_impact_color)
    .skip 0x10
PORT_LABEL(D_00355CC0)
    .skip 0x20
PORT_LABEL(effect_color_32_vec4)
    .skip 0x10
PORT_LABEL(D_00355CF0)
    .skip 0x10
PORT_LABEL(D_00355D00)
    .skip 0x10
PORT_LABEL(D_00355D10)
    .skip 0x20
PORT_LABEL(D_00355D30)
    .skip 0x10
PORT_LABEL(track_spark_kinds)
    .skip 0x10
PORT_LABEL(D_00355D50)
    .skip 0x10
PORT_LABEL(D_00355D60)
    .skip 0x10
PORT_LABEL(D_00355D70)
    .skip 0x10
PORT_LABEL(D_00355D80)
    .skip 0x10
PORT_LABEL(D_00355D90)
    .skip 0x10
PORT_LABEL(D_00355DA0)
    .skip 0x10
PORT_LABEL(player_spell_scale_vec4)
    .skip 0x20
PORT_LABEL(D_00355DD0)
    .skip 0x10
PORT_LABEL(D_00355DE0)
    .skip 0x10
PORT_LABEL(D_00355DF0)
    .skip 0x10
PORT_LABEL(D_00355E00)
    .skip 0x10
PORT_LABEL(D_00355E10)
    .skip 0x10
PORT_LABEL(D_00355E20)
    .skip 0x10
PORT_LABEL(D_00355E30)
    .skip 0x10
PORT_LABEL(pillar_beam_rotation)
    .skip 0x10
PORT_LABEL(D_00355E50)
    .skip 0x10
PORT_LABEL(D_00355E60)
    .skip 0x10
PORT_LABEL(D_00355E70)
    .skip 0x10
PORT_LABEL(D_00355E80)
    .skip 0x10
PORT_LABEL(D_00355E90)
    .skip 0x10
PORT_LABEL(D_00355EA0)
    .skip 0x10
PORT_LABEL(D_00355EB0)
    .skip 0x10
PORT_LABEL(D_00355EC0)
    .skip 0x10
PORT_LABEL(D_00355ED0)
    .skip 0x20
PORT_LABEL(D_00355EF0)
    .skip 0x10
PORT_LABEL(D_00355F00)
    .skip 0x40
PORT_LABEL(D_00355F40)
    .skip 0x10
PORT_LABEL(D_00355F50)
    .skip 0x40
PORT_LABEL(D_00355F90)
    .skip 0x10
PORT_LABEL(D_00355FA0)
    .skip 0x80
PORT_LABEL(D_00356020)
    .skip 0x10
PORT_LABEL(D_00356030)
    .skip 0x10
PORT_LABEL(D_00356040)
    .skip 0x10
PORT_LABEL(D_00356050)
    .skip 0x10
PORT_LABEL(D_00356060)
    .skip 0x30
PORT_LABEL(D_00356090)
    .skip 0x10
PORT_LABEL(D_003560A0)
    .skip 0x10
PORT_LABEL(D_003560B0)
    .skip 0x10
PORT_LABEL(D_003560C0)
    .skip 0x10
PORT_LABEL(D_003560D0)
    .skip 0x10
PORT_LABEL(D_003560E0)
    .skip 0x40
PORT_LABEL(D_00356120)
    .skip 0x10
PORT_LABEL(D_00356130)
    .skip 0x30
PORT_LABEL(D_00356160)
    .skip 0x10
PORT_LABEL(D_00356170)
    .skip 0x30
PORT_LABEL(D_003561A0)
    .skip 0x10
PORT_LABEL(D_003561B0)
    .skip 0x790
PORT_LABEL(D_00356940)
    .skip 0x10
PORT_LABEL(D_00356950)
    .skip 0x28
PORT_LABEL(D_00356978)
    .skip 0x4E98
PORT_LABEL(game_frame_counter)
    .skip 0x8
PORT_LABEL(pad_enabled)
    .skip 0x4
PORT_LABEL(D_0035B81C)
    .skip 0x8
PORT_LABEL(current_stage_id)
    .skip 0x4
PORT_LABEL(pad_buttons_held)
    .skip 0x4
PORT_LABEL(pad_buttons_pressed)
    .skip 0x4
PORT_LABEL(pad_debug_buttons_held)
    .skip 0x4
PORT_LABEL(pad_debug_buttons_pressed)
    .skip 0x4
PORT_LABEL(D_0035B838)
    .skip 0x4
PORT_LABEL(D_0035B83C)
    .skip 0x8
PORT_LABEL(D_0035B844)
    .skip 0x8
PORT_LABEL(memory_arena_primary_size)
    .skip 0x8
PORT_LABEL(memory_arena_mid_size)
    .skip 0x4
PORT_LABEL(memory_arena_tail_size)
    .skip 0x4
PORT_LABEL(memory_arena_main_offset)
    .skip 0x4
PORT_LABEL(memory_arena_sub_offset)
    .skip 0x30
PORT_LABEL(context1_buffer_half)
    .skip 0x4
PORT_LABEL(context2_buffer_half)
    .skip 0x4
PORT_LABEL(gif_packet_index)
    .skip 0x4
PORT_LABEL(timer_overflow_count)
    .skip 0x28
PORT_LABEL(stage_shadow_receiver_count)
    .skip 0x4
PORT_LABEL(actor_shadow_caster_count)
    .skip 0x1C
PORT_LABEL(tex_slot_upper_bank)
    .skip 0x54
PORT_LABEL(vsync_even_field)
    .skip 0x8
PORT_LABEL(model_strip_tex0)
    .skip 0x8
PORT_LABEL(D_0035B948)
    .skip 0x24
PORT_LABEL(D_0035B96C)
    .skip 0x8
PORT_LABEL(D_0035B974)
    .skip 0x2C
PORT_LABEL(D_0035B9A0)
    .skip 0x18
PORT_LABEL(D_0035B9B8)
    .skip 0x4
PORT_LABEL(D_0035B9BC)
    .skip 0x4
PORT_LABEL(D_0035B9C0)
    .skip 0x4
PORT_LABEL(D_0035B9C4)
    .skip 0x18
PORT_LABEL(D_0035B9DC)
    .skip 0x4
PORT_LABEL(D_0035B9E0)
    .skip 0x4
PORT_LABEL(D_0035B9E4)
    .skip 0x4
PORT_LABEL(D_0035B9E8)
    .skip 0x4
PORT_LABEL(D_0035B9EC)
    .skip 0x4
PORT_LABEL(D_0035B9F0)
    .skip 0x4
PORT_LABEL(D_0035B9F4)
    .skip 0x4
PORT_LABEL(D_0035B9F8)
    .skip 0x4
PORT_LABEL(D_0035B9FC)
    .skip 0x4
PORT_LABEL(D_0035BA00)
    .skip 0x4
PORT_LABEL(stalker_speed_damping)
    .skip 0x4
PORT_LABEL(D_0035BA08)
    .skip 0x4
PORT_LABEL(D_0035BA0C)
    .skip 0x8
PORT_LABEL(D_0035BA14)
    .skip 0x4
PORT_LABEL(D_0035BA18)
    .skip 0x4
PORT_LABEL(D_0035BA1C)
    .skip 0x4
PORT_LABEL(D_0035BA20)
    .skip 0x4
PORT_LABEL(D_0035BA24)
    .skip 0x4
PORT_LABEL(D_0035BA28)
    .skip 0x4
PORT_LABEL(D_0035BA2C)
    .skip 0x4
PORT_LABEL(D_0035BA30)
    .skip 0x8
PORT_LABEL(D_0035BA38)
    .skip 0x4
PORT_LABEL(D_0035BA3C)
    .skip 0x4
PORT_LABEL(D_0035BA40)
    .skip 0x4
PORT_LABEL(D_0035BA44)
    .skip 0x4
PORT_LABEL(D_0035BA48)
    .skip 0x4
PORT_LABEL(D_0035BA4C)
    .skip 0x4
PORT_LABEL(D_0035BA50)
    .skip 0x4
PORT_LABEL(D_0035BA54)
    .skip 0x4
PORT_LABEL(D_0035BA58)
    .skip 0x4
PORT_LABEL(D_0035BA5C)
    .skip 0x4
PORT_LABEL(D_0035BA60)
    .skip 0x4
PORT_LABEL(D_0035BA64)
    .skip 0x4
PORT_LABEL(D_0035BA68)
    .skip 0x4
PORT_LABEL(D_0035BA6C)
    .skip 0x4
PORT_LABEL(D_0035BA70)
    .skip 0x4
PORT_LABEL(D_0035BA74)
    .skip 0x4
PORT_LABEL(D_0035BA78)
    .skip 0x4
PORT_LABEL(D_0035BA7C)
    .skip 0x4
PORT_LABEL(D_0035BA80)
    .skip 0x4
PORT_LABEL(D_0035BA84)
    .skip 0x4
PORT_LABEL(D_0035BA88)
    .skip 0x4
PORT_LABEL(D_0035BA8C)
    .skip 0x4
PORT_LABEL(D_0035BA90)
    .skip 0x4
PORT_LABEL(D_0035BA94)
    .skip 0x4
PORT_LABEL(D_0035BA98)
    .skip 0x4
PORT_LABEL(D_0035BA9C)
    .skip 0x4
PORT_LABEL(D_0035BAA0)
    .skip 0x4
PORT_LABEL(D_0035BAA4)
    .skip 0x4
PORT_LABEL(D_0035BAA8)
    .skip 0x4
PORT_LABEL(D_0035BAAC)
    .skip 0x4
PORT_LABEL(D_0035BAB0)
    .skip 0x4
PORT_LABEL(D_0035BAB4)
    .skip 0x4
PORT_LABEL(D_0035BAB8)
    .skip 0x4
PORT_LABEL(D_0035BABC)
    .skip 0x4
PORT_LABEL(D_0035BAC0)
    .skip 0x30
PORT_LABEL(D_0035BAF0)
    .skip 0x4
PORT_LABEL(D_0035BAF4)
    .skip 0x4
PORT_LABEL(D_0035BAF8)
    .skip 0x4
PORT_LABEL(D_0035BAFC)
    .skip 0x4
PORT_LABEL(D_0035BB00)
    .skip 0x4
PORT_LABEL(D_0035BB04)
    .skip 0x4
PORT_LABEL(D_0035BB08)
    .skip 0x4
PORT_LABEL(D_0035BB0C)
    .skip 0x4
PORT_LABEL(D_0035BB10)
    .skip 0x4
PORT_LABEL(D_0035BB14)
    .skip 0x4
PORT_LABEL(D_0035BB18)
    .skip 0x4
PORT_LABEL(D_0035BB1C)
    .skip 0x4
PORT_LABEL(D_0035BB20)
    .skip 0x4
PORT_LABEL(D_0035BB24)
    .skip 0x4
PORT_LABEL(D_0035BB28)
    .skip 0x4
PORT_LABEL(D_0035BB2C)
    .skip 0xC
PORT_LABEL(D_0035BB38)
    .skip 0x8
PORT_LABEL(D_0035BB40)
    .skip 0x4
PORT_LABEL(D_0035BB44)
    .skip 0xC
PORT_LABEL(D_0035BB50)
    .skip 0x4
PORT_LABEL(D_0035BB54)
    .skip 0x4
PORT_LABEL(D_0035BB58)
    .skip 0x4
PORT_LABEL(D_0035BB5C)
    .skip 0x4
PORT_LABEL(D_0035BB60)
    .skip 0x4
PORT_LABEL(D_0035BB64)
    .skip 0x4
PORT_LABEL(D_0035BB68)
    .skip 0x4
PORT_LABEL(D_0035BB6C)
    .skip 0x4
PORT_LABEL(D_0035BB70)
    .skip 0x4
PORT_LABEL(D_0035BB74)
    .skip 0x4
PORT_LABEL(D_0035BB78)
    .skip 0x4
PORT_LABEL(D_0035BB7C)
    .skip 0x4
PORT_LABEL(D_0035BB80)
    .skip 0x4
PORT_LABEL(D_0035BB84)
    .skip 0x4
PORT_LABEL(D_0035BB88)
    .skip 0x4
PORT_LABEL(D_0035BB8C)
    .skip 0x4
PORT_LABEL(D_0035BB90)
    .skip 0x4
PORT_LABEL(D_0035BB94)
    .skip 0x4
PORT_LABEL(D_0035BB98)
    .skip 0x4
PORT_LABEL(D_0035BB9C)
    .skip 0x4
PORT_LABEL(D_0035BBA0)
    .skip 0x4
PORT_LABEL(D_0035BBA4)
    .skip 0x8
PORT_LABEL(D_0035BBAC)
    .skip 0x4
PORT_LABEL(D_0035BBB0)
    .skip 0x4
PORT_LABEL(D_0035BBB4)
    .skip 0x4
PORT_LABEL(orb_stalker_step_speed)
    .skip 0x4
PORT_LABEL(orb_stalker_speed_decay)
    .skip 0x4
PORT_LABEL(D_0035BBC0)
    .skip 0x4
PORT_LABEL(D_0035BBC4)
    .skip 0x4
PORT_LABEL(D_0035BBC8)
    .skip 0x8
PORT_LABEL(orb_stalker_peer_distance)
    .skip 0x4
PORT_LABEL(orb_stalker_goal_offset)
    .skip 0x4
PORT_LABEL(orb_stalker_goal_radius)
    .skip 0x4
PORT_LABEL(orb_stalker_move_min_frames)
    .skip 0x4
PORT_LABEL(orb_stalker_move_max_frames)
    .skip 0x4
PORT_LABEL(D_0035BBE4)
    .skip 0x4
PORT_LABEL(orb_stalker_turn_decay)
    .skip 0x4
PORT_LABEL(D_0035BBEC)
    .skip 0x4
PORT_LABEL(orb_stalker_max_turn_deg)
    .skip 0x8
PORT_LABEL(D_0035BBF8)
    .skip 0x4
PORT_LABEL(D_0035BBFC)
    .skip 0x4
PORT_LABEL(D_0035BC00)
    .skip 0x8
PORT_LABEL(D_0035BC08)
    .skip 0x4
PORT_LABEL(D_0035BC0C)
    .skip 0x4
PORT_LABEL(D_0035BC10)
    .skip 0x8
PORT_LABEL(D_0035BC18)
    .skip 0x4
PORT_LABEL(D_0035BC1C)
    .skip 0x4
PORT_LABEL(D_0035BC20)
    .skip 0x4
PORT_LABEL(D_0035BC24)
    .skip 0x4
PORT_LABEL(D_0035BC28)
    .skip 0x4
PORT_LABEL(D_0035BC2C)
    .skip 0xC
PORT_LABEL(D_0035BC38)
    .skip 0x4
PORT_LABEL(D_0035BC3C)
    .skip 0x4
PORT_LABEL(D_0035BC40)
    .skip 0x8
PORT_LABEL(D_0035BC48)
    .skip 0x8
PORT_LABEL(D_0035BC50)
    .skip 0x4
PORT_LABEL(D_0035BC54)
    .skip 0x4
PORT_LABEL(D_0035BC58)
    .skip 0x4
PORT_LABEL(D_0035BC5C)
    .skip 0xC
PORT_LABEL(D_0035BC68)
    .skip 0x4
PORT_LABEL(D_0035BC6C)
    .skip 0x4
PORT_LABEL(D_0035BC70)
    .skip 0x4
PORT_LABEL(D_0035BC74)
    .skip 0x14
PORT_LABEL(D_0035BC88)
    .skip 0x4
PORT_LABEL(D_0035BC8C)
    .skip 0x4
PORT_LABEL(D_0035BC90)
    .skip 0x4
PORT_LABEL(D_0035BC94)
    .skip 0x4
PORT_LABEL(D_0035BC98)
    .skip 0x4
PORT_LABEL(D_0035BC9C)
    .skip 0x4
PORT_LABEL(D_0035BCA0)
    .skip 0x4
PORT_LABEL(D_0035BCA4)
    .skip 0x4
PORT_LABEL(D_0035BCA8)
    .skip 0x4
PORT_LABEL(D_0035BCAC)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_takeoff_blend)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_aim_offset_deg)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_jump_speed)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_gravity)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_start_speed)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_accel)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_max_deg)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_decay)
    .skip 0x4
PORT_LABEL(guardian_leaper_spin_stop_speed)
    .skip 0x4
PORT_LABEL(D_0035BCD4)
    .skip 0x4
PORT_LABEL(D_0035BCD8)
    .skip 0x4
PORT_LABEL(D_0035BCDC)
    .skip 0x4
PORT_LABEL(D_0035BCE0)
    .skip 0x4
PORT_LABEL(D_0035BCE4)
    .skip 0x4
PORT_LABEL(D_0035BCE8)
    .skip 0x4
PORT_LABEL(D_0035BCEC)
    .skip 0x4
PORT_LABEL(D_0035BCF0)
    .skip 0x4
PORT_LABEL(D_0035BCF4)
    .skip 0x4
PORT_LABEL(D_0035BCF8)
    .skip 0x4
PORT_LABEL(D_0035BCFC)
    .skip 0x4
PORT_LABEL(D_0035BD00)
    .skip 0x4
PORT_LABEL(D_0035BD04)
    .skip 0x4
PORT_LABEL(D_0035BD08)
    .skip 0x4
PORT_LABEL(D_0035BD0C)
    .skip 0x4
PORT_LABEL(D_0035BD10)
    .skip 0x4
PORT_LABEL(D_0035BD14)
    .skip 0x4
PORT_LABEL(D_0035BD18)
    .skip 0x4
PORT_LABEL(D_0035BD1C)
    .skip 0x4
PORT_LABEL(D_0035BD20)
    .skip 0x4
PORT_LABEL(D_0035BD24)
    .skip 0x4
PORT_LABEL(D_0035BD28)
    .skip 0x4
PORT_LABEL(D_0035BD2C)
    .skip 0x4
PORT_LABEL(D_0035BD30)
    .skip 0x4
PORT_LABEL(D_0035BD34)
    .skip 0x4
PORT_LABEL(D_0035BD38)
    .skip 0x4
PORT_LABEL(D_0035BD3C)
    .skip 0x4
PORT_LABEL(D_0035BD40)
    .skip 0x4
PORT_LABEL(D_0035BD44)
    .skip 0x4
PORT_LABEL(D_0035BD48)
    .skip 0x4
PORT_LABEL(D_0035BD4C)
    .skip 0x4
PORT_LABEL(D_0035BD50)
    .skip 0x4
PORT_LABEL(D_0035BD54)
    .skip 0x4
PORT_LABEL(D_0035BD58)
    .skip 0x4
PORT_LABEL(D_0035BD5C)
    .skip 0x4
PORT_LABEL(D_0035BD60)
    .skip 0x4
PORT_LABEL(D_0035BD64)
    .skip 0x8
PORT_LABEL(D_0035BD6C)
    .skip 0x4
PORT_LABEL(D_0035BD70)
    .skip 0x4
PORT_LABEL(D_0035BD74)
    .skip 0x4
PORT_LABEL(D_0035BD78)
    .skip 0x4
PORT_LABEL(D_0035BD7C)
    .skip 0x4
PORT_LABEL(D_0035BD80)
    .skip 0x4
PORT_LABEL(D_0035BD84)
    .skip 0x4
PORT_LABEL(D_0035BD88)
    .skip 0x4
PORT_LABEL(D_0035BD8C)
    .skip 0xC
PORT_LABEL(D_0035BD98)
    .skip 0x4
PORT_LABEL(D_0035BD9C)
    .skip 0x4
PORT_LABEL(D_0035BDA0)
    .skip 0x4
PORT_LABEL(D_0035BDA4)
    .skip 0x4
PORT_LABEL(D_0035BDA8)
    .skip 0x4
PORT_LABEL(D_0035BDAC)
    .skip 0x4
PORT_LABEL(D_0035BDB0)
    .skip 0x4
PORT_LABEL(D_0035BDB4)
    .skip 0x4
PORT_LABEL(D_0035BDB8)
    .skip 0x4
PORT_LABEL(D_0035BDBC)
    .skip 0x4
PORT_LABEL(D_0035BDC0)
    .skip 0x4
PORT_LABEL(D_0035BDC4)
    .skip 0x4
PORT_LABEL(D_0035BDC8)
    .skip 0x4
PORT_LABEL(D_0035BDCC)
    .skip 0x4
PORT_LABEL(D_0035BDD0)
    .skip 0x4
PORT_LABEL(D_0035BDD4)
    .skip 0x4
PORT_LABEL(D_0035BDD8)
    .skip 0x4
PORT_LABEL(D_0035BDDC)
    .skip 0x4
PORT_LABEL(D_0035BDE0)
    .skip 0x4
PORT_LABEL(D_0035BDE4)
    .skip 0x4
PORT_LABEL(D_0035BDE8)
    .skip 0x8
PORT_LABEL(D_0035BDF0)
    .skip 0x4
PORT_LABEL(D_0035BDF4)
    .skip 0x4
PORT_LABEL(D_0035BDF8)
    .skip 0x4
PORT_LABEL(D_0035BDFC)
    .skip 0x4
PORT_LABEL(D_0035BE00)
    .skip 0x4
PORT_LABEL(D_0035BE04)
    .skip 0x4
PORT_LABEL(D_0035BE08)
    .skip 0x4
PORT_LABEL(D_0035BE0C)
    .skip 0x4
PORT_LABEL(D_0035BE10)
    .skip 0xC
PORT_LABEL(D_0035BE1C)
    .skip 0x4
PORT_LABEL(D_0035BE20)
    .skip 0x4
PORT_LABEL(D_0035BE24)
    .skip 0x4
PORT_LABEL(D_0035BE28)
    .skip 0x10
PORT_LABEL(D_0035BE38)
    .skip 0x4
PORT_LABEL(D_0035BE3C)
    .skip 0x4
PORT_LABEL(D_0035BE40)
    .skip 0x4
PORT_LABEL(D_0035BE44)
    .skip 0x4
PORT_LABEL(D_0035BE48)
    .skip 0x4
PORT_LABEL(D_0035BE4C)
    .skip 0x4
PORT_LABEL(D_0035BE50)
    .skip 0x4
PORT_LABEL(D_0035BE54)
    .skip 0x4
PORT_LABEL(D_0035BE58)
    .skip 0x8
PORT_LABEL(D_0035BE60)
    .skip 0x8
PORT_LABEL(D_0035BE68)
    .skip 0x4
PORT_LABEL(D_0035BE6C)
    .skip 0x4
PORT_LABEL(D_0035BE70)
    .skip 0x4
PORT_LABEL(D_0035BE74)
    .skip 0x4
PORT_LABEL(D_0035BE78)
    .skip 0x4
PORT_LABEL(D_0035BE7C)
    .skip 0x14
PORT_LABEL(D_0035BE90)
    .skip 0x4
PORT_LABEL(D_0035BE94)
    .skip 0x4
PORT_LABEL(D_0035BE98)
    .skip 0x4
PORT_LABEL(D_0035BE9C)
    .skip 0x4
PORT_LABEL(D_0035BEA0)
    .skip 0x4
PORT_LABEL(D_0035BEA4)
    .skip 0x4
PORT_LABEL(D_0035BEA8)
    .skip 0x4
PORT_LABEL(D_0035BEAC)
    .skip 0x4
PORT_LABEL(D_0035BEB0)
    .skip 0x4
PORT_LABEL(D_0035BEB4)
    .skip 0x4
PORT_LABEL(D_0035BEB8)
    .skip 0x4
PORT_LABEL(D_0035BEBC)
    .skip 0x4
PORT_LABEL(D_0035BEC0)
    .skip 0x4
PORT_LABEL(D_0035BEC4)
    .skip 0x4
PORT_LABEL(D_0035BEC8)
    .skip 0x4
PORT_LABEL(D_0035BECC)
    .skip 0x4
PORT_LABEL(D_0035BED0)
    .skip 0x4
PORT_LABEL(D_0035BED4)
    .skip 0x4
PORT_LABEL(D_0035BED8)
    .skip 0x4
PORT_LABEL(D_0035BEDC)
    .skip 0x4
PORT_LABEL(D_0035BEE0)
    .skip 0x4
PORT_LABEL(D_0035BEE4)
    .skip 0x4
PORT_LABEL(D_0035BEE8)
    .skip 0x4
PORT_LABEL(D_0035BEEC)
    .skip 0x4
PORT_LABEL(D_0035BEF0)
    .skip 0x4
PORT_LABEL(D_0035BEF4)
    .skip 0x10
PORT_LABEL(D_0035BF04)
    .skip 0x4
PORT_LABEL(D_0035BF08)
    .skip 0x4
PORT_LABEL(D_0035BF0C)
    .skip 0x4
PORT_LABEL(D_0035BF10)
    .skip 0x4
PORT_LABEL(D_0035BF14)
    .skip 0x4
PORT_LABEL(D_0035BF18)
    .skip 0x4
PORT_LABEL(D_0035BF1C)
    .skip 0x4
PORT_LABEL(D_0035BF20)
    .skip 0x4
PORT_LABEL(D_0035BF24)
    .skip 0x4
PORT_LABEL(D_0035BF28)
    .skip 0x4
PORT_LABEL(D_0035BF2C)
    .skip 0x4
PORT_LABEL(D_0035BF30)
    .skip 0x4
PORT_LABEL(D_0035BF34)
    .skip 0x4
PORT_LABEL(guardian_side_gain)
    .skip 0x4
PORT_LABEL(guardian_strafe_speed)
    .skip 0x4
PORT_LABEL(guardian_side_limit)
    .skip 0x4
PORT_LABEL(guardian_strafe_limit)
    .skip 0x4
PORT_LABEL(guardian_strafe_damping)
    .skip 0x4
PORT_LABEL(guardian_pitch_max)
    .skip 0x4
PORT_LABEL(guardian_pitch_min)
    .skip 0x4
PORT_LABEL(D_0035BF54)
    .skip 0x4
PORT_LABEL(guardian_yaw_near)
    .skip 0x4
PORT_LABEL(guardian_yaw_mid)
    .skip 0x4
PORT_LABEL(guardian_yaw_far)
    .skip 0x4
PORT_LABEL(D_0035BF64)
    .skip 0x4
PORT_LABEL(D_0035BF68)
    .skip 0x4
PORT_LABEL(D_0035BF6C)
    .skip 0x4
PORT_LABEL(D_0035BF70)
    .skip 0x4
PORT_LABEL(D_0035BF74)
    .skip 0x4
PORT_LABEL(D_0035BF78)
    .skip 0x4
PORT_LABEL(D_0035BF7C)
    .skip 0x4
PORT_LABEL(D_0035BF80)
    .skip 0x4
PORT_LABEL(D_0035BF84)
    .skip 0x4
PORT_LABEL(D_0035BF88)
    .skip 0x4
PORT_LABEL(D_0035BF8C)
    .skip 0x4
PORT_LABEL(D_0035BF90)
    .skip 0x4
PORT_LABEL(D_0035BF94)
    .skip 0x4
PORT_LABEL(D_0035BF98)
    .skip 0x4
PORT_LABEL(D_0035BF9C)
    .skip 0x4
PORT_LABEL(D_0035BFA0)
    .skip 0x4
PORT_LABEL(D_0035BFA4)
    .skip 0x4
PORT_LABEL(D_0035BFA8)
    .skip 0x4
PORT_LABEL(D_0035BFAC)
    .skip 0x4
PORT_LABEL(D_0035BFB0)
    .skip 0x4
PORT_LABEL(D_0035BFB4)
    .skip 0x8
PORT_LABEL(D_0035BFBC)
    .skip 0x4
PORT_LABEL(D_0035BFC0)
    .skip 0x4
PORT_LABEL(D_0035BFC4)
    .skip 0x4
PORT_LABEL(D_0035BFC8)
    .skip 0x4
PORT_LABEL(D_0035BFCC)
    .skip 0x4
PORT_LABEL(D_0035BFD0)
    .skip 0x4
PORT_LABEL(D_0035BFD4)
    .skip 0x4
PORT_LABEL(D_0035BFD8)
    .skip 0x4
PORT_LABEL(D_0035BFDC)
    .skip 0x4
PORT_LABEL(D_0035BFE0)
    .skip 0x4
PORT_LABEL(orb_volley_shots_min)
    .skip 0x4
PORT_LABEL(orb_volley_shots_max)
    .skip 0x4
PORT_LABEL(orb_volley_delay_min)
    .skip 0x4
PORT_LABEL(orb_volley_delay_max)
    .skip 0x4
PORT_LABEL(orb_volley_dist_min)
    .skip 0x4
PORT_LABEL(orb_volley_dist_max)
    .skip 0x4
PORT_LABEL(orb_charge_delay_min)
    .skip 0x4
PORT_LABEL(orb_charge_delay_max)
    .skip 0x4
PORT_LABEL(orb_charge_speed)
    .skip 0x4
PORT_LABEL(orb_charge_steer)
    .skip 0x4
PORT_LABEL(orb_charge_max_speed)
    .skip 0x4
PORT_LABEL(orb_charge_hit_speed)
    .skip 0x4
PORT_LABEL(D_0035C014)
    .skip 0x4
PORT_LABEL(D_0035C018)
    .skip 0x4
PORT_LABEL(D_0035C01C)
    .skip 0x4
PORT_LABEL(D_0035C020)
    .skip 0x4
PORT_LABEL(D_0035C024)
    .skip 0x4
PORT_LABEL(D_0035C028)
    .skip 0x4
PORT_LABEL(D_0035C02C)
    .skip 0x4
PORT_LABEL(orb_height_ease)
    .skip 0x4
PORT_LABEL(orb_height_step)
    .skip 0x4
PORT_LABEL(D_0035C038)
    .skip 0x38
PORT_LABEL(D_0035C070)
    .skip 0x4
PORT_LABEL(D_0035C074)
    .skip 0x4
PORT_LABEL(D_0035C078)
    .skip 0x4
PORT_LABEL(D_0035C07C)
    .skip 0x4
PORT_LABEL(D_0035C080)
    .skip 0x4
PORT_LABEL(D_0035C084)
    .skip 0x4
PORT_LABEL(D_0035C088)
    .skip 0x4
PORT_LABEL(D_0035C08C)
    .skip 0x4
PORT_LABEL(D_0035C090)
    .skip 0x4
PORT_LABEL(D_0035C094)
    .skip 0x4
PORT_LABEL(D_0035C098)
    .skip 0x4
PORT_LABEL(D_0035C09C)
    .skip 0x4
PORT_LABEL(D_0035C0A0)
    .skip 0x4
PORT_LABEL(D_0035C0A4)
    .skip 0x4
PORT_LABEL(D_0035C0A8)
    .skip 0x4
PORT_LABEL(D_0035C0AC)
    .skip 0x14
PORT_LABEL(D_0035C0C0)
    .skip 0x4
PORT_LABEL(D_0035C0C4)
    .skip 0x4
PORT_LABEL(D_0035C0C8)
    .skip 0x4
PORT_LABEL(strafe_hop_speed)
    .skip 0x4
PORT_LABEL(strafe_hop_damping)
    .skip 0x4
PORT_LABEL(strafe_rest_damping)
    .skip 0x8
PORT_LABEL(strafe_turn_rate)
    .skip 0x4
PORT_LABEL(home_return_watch_time)
    .skip 0x4
PORT_LABEL(D_0035C0E4)
    .skip 0x4
PORT_LABEL(D_0035C0E8)
    .skip 0x4
PORT_LABEL(D_0035C0EC)
    .skip 0x4
PORT_LABEL(D_0035C0F0)
    .skip 0x4
PORT_LABEL(D_0035C0F4)
    .skip 0x4
PORT_LABEL(D_0035C0F8)
    .skip 0x4
PORT_LABEL(D_0035C0FC)
    .skip 0x4
PORT_LABEL(D_0035C100)
    .skip 0x4
PORT_LABEL(D_0035C104)
    .skip 0x4
PORT_LABEL(D_0035C108)
    .skip 0x4
PORT_LABEL(D_0035C10C)
    .skip 0x4
PORT_LABEL(D_0035C110)
    .skip 0x4
PORT_LABEL(D_0035C114)
    .skip 0x4
PORT_LABEL(D_0035C118)
    .skip 0x4
PORT_LABEL(D_0035C11C)
    .skip 0x4
PORT_LABEL(D_0035C120)
    .skip 0x4
PORT_LABEL(D_0035C124)
    .skip 0x4
PORT_LABEL(D_0035C128)
    .skip 0xC
PORT_LABEL(D_0035C134)
    .skip 0x4
PORT_LABEL(D_0035C138)
    .skip 0x4
PORT_LABEL(wind_zone_strength)
    .skip 0x4
PORT_LABEL(wind_zone_half_width)
    .skip 0x4
PORT_LABEL(D_0035C144)
    .skip 0x4
PORT_LABEL(wind_zone_depth)
    .skip 0x4
PORT_LABEL(D_0035C14C)
    .skip 0x4
PORT_LABEL(wind_zone_drift_damping)
    .skip 0x68
PORT_LABEL(D_0035C1B8)
    .skip 0x4
PORT_LABEL(D_0035C1BC)
    .skip 0x4
PORT_LABEL(D_0035C1C0)
    .skip 0x4
PORT_LABEL(bgm_iop_header_addr)
    .skip 0x4
PORT_LABEL(bgm_iop_sample_addr)
    .skip 0x4
PORT_LABEL(sound_stream_active)
    .skip 0x4
PORT_LABEL(voice_stream_located)
    .skip 0x8
PORT_LABEL(D_0035C1D8)
    .skip 0x10
PORT_LABEL(D_0035C1E8)
    .skip 0x150
PORT_LABEL(hud_hp_flash_timer)
    .skip 0x4
PORT_LABEL(hud_previous_hp)
    .skip 0x4
PORT_LABEL(D_0035C340)
    .skip 0x8
PORT_LABEL(D_0035C348)
    .skip 0x28
PORT_LABEL(spell_target_count)
    .skip 0x14
PORT_LABEL(D_0035C384)
    .skip 0x44
PORT_LABEL(movie_video_thread_id)
    .skip 0x4
PORT_LABEL(movie_idle_thread_id)
    .skip 0x4
PORT_LABEL(movie_main_thread_id)
    .skip 0x4
PORT_LABEL(movie_file_fd)
    .skip 0x4
PORT_LABEL(movie_file_size)
    .skip 0x8
PORT_LABEL(movie_playback_result)
    .skip 0x2C
PORT_LABEL(debug_tuning_page)
    .skip 0x80
PORT_LABEL(D_0035C48C)
    .skip 0x4
PORT_LABEL(D_0035C490)
    .skip 0x4
PORT_LABEL(D_0035C494)
    .skip 0x4
PORT_LABEL(D_0035C498)
    .skip 0x8
PORT_LABEL(enemy_debug_body_hp)
    .skip 0x2
PORT_LABEL(enemy_debug_body_damage_hp)
    .skip 0x2
PORT_LABEL(enemy_debug_body_radius)
    .skip 0x2
PORT_LABEL(enemy_debug_body_height)
    .skip 0xA
PORT_LABEL(bgm_load_step)
    .skip 0x4
PORT_LABEL(bgm_pending_id)
    .skip 0x4
PORT_LABEL(bgm_transfer_substep)
    .skip 0x4
PORT_LABEL(bgm_voice_upload_substep)
    .skip 0x14
PORT_LABEL(D_0035C4D0)
    .skip 0x4
PORT_LABEL(shop_gems_owned)
    .skip 0x4
PORT_LABEL(shop_gems_needed)
    .skip 0x4
PORT_LABEL(shop_gems_selected)
    .skip 0x4
PORT_LABEL(shop_menu_idx)
    .skip 0x8
PORT_LABEL(D_0035C4E8)
    .skip 0x8
PORT_LABEL(ring_menu_entry_count)
    .skip 0x14
PORT_LABEL(menu_cursor_x)
    .skip 0x4
PORT_LABEL(menu_cursor_y)
    .skip 0x4
PORT_LABEL(menu_cursor_drawn_x)
    .skip 0x4
PORT_LABEL(menu_cursor_drawn_y)
    .skip 0xC
PORT_LABEL(mc_access_icon_frame)
    .skip 0x4
PORT_LABEL(mc_menu_port)
    .skip 0x4
PORT_LABEL(menu_key_repeat_frames)
    .skip 0x20
PORT_LABEL(hud_hp_change_from)
    .skip 0x4
PORT_LABEL(hud_hp_change_frame)
    .skip 0x4
PORT_LABEL(D_0035C54C)
    .skip 0x1B4
PORT_LABEL(memory_pool_storage)
    .skip 0x1500000
PORT_LABEL(D_0185C700)
    .skip 0x60000
PORT_LABEL(D_018BC700)
    .skip 0x20000
PORT_LABEL(common_archive_buf)
    .skip 0x200000
PORT_LABEL(D_01ADC700)
    .skip 0x190
PORT_LABEL(D_01ADC890)
    .skip 0x190
PORT_LABEL(D_01ADCA20)
    .skip 0x190
PORT_LABEL(D_01ADCBB0)
    .skip 0x980
PORT_LABEL(gs_stage_state_packet)
    .skip 0x190
PORT_LABEL(gs_black_fog_state_packet)
    .skip 0x190
PORT_LABEL(gs_alpha_packet)
    .skip 0x80
PORT_LABEL(gs_test_packet)
    .skip 0x80
PORT_LABEL(gs_zbuf_packet)
    .skip 0x80
PORT_LABEL(gs_texa_packet)
    .skip 0x80
PORT_LABEL(gs_fogcol_packet)
    .skip 0x80
PORT_LABEL(gs_tex1_packet)
    .skip 0x80
PORT_LABEL(gs_tex2_packet)
    .skip 0xB0
PORT_LABEL(tex_gs_load_image)
    .skip 0x60
PORT_LABEL(gs_reverse_copy_packet)
    .skip 0x100
PORT_LABEL(gs_copy_packet)
    .skip 0x500
PORT_LABEL(stage_hook_vars)
    .skip 0x80
PORT_LABEL(stage_hook_floats)
    .skip 0x1A0
PORT_LABEL(D_01ADE480)
    .skip 0x40
PORT_LABEL(D_01ADE4C0)
    .skip 0x50
PORT_LABEL(wyvern_chain_points)
    .skip 0x70
PORT_LABEL(enemy_debug_transform)
    .skip 0x290
PORT_LABEL(ring_menu_work)
    .skip 0x138
PORT_LABEL(item_cursor_interp)
    .skip 0x48
PORT_LABEL(D_01ADE990)
    .skip 0x410
PORT_LABEL(hud_text_color)
    .skip 0x10
PORT_LABEL(item_format_text_buf)
    .skip 0x100
PORT_LABEL(icon_images)
    .skip 0x40000
PORT_LABEL(D_01B1EEB0)
    .skip 0x5CA50
PORT_LABEL(sound_rpc_file_name)
    .skip 0x100
PORT_LABEL(D_01B7BA00)
    .skip 0xA0

/* aligned for the PC */
    .balign 16
PORT_LABEL(D_00330208) /* PS2 0x00330208 */
    .skip 0x10
PORT_LABEL(D_00330218) /* PS2 0x00330218 */
    .skip 0x10
PORT_LABEL(D_00330228) /* PS2 0x00330228 */
    .skip 0x10
    .balign 16
PORT_LABEL(D_003306F8) /* PS2 0x003306F8 */
    .skip 0x40
    .balign 16
PORT_LABEL(magic_level_labels) /* PS2 0x00342E38 */
    .skip 0x30
    .balign 16
PORT_LABEL(debug_tune_mask) /* PS2 0x0034D1B8 */
    .skip 0x10
    .balign 16
PORT_LABEL(wyvern_bone_lengths) /* PS2 0x01ADE598 */
    .skip 0x1C
    .balign 16
PORT_LABEL(ring_owned_bits) /* PS2 0x01ADE968 */
    .skip 0x10

/* pointers */
    .balign 16
PORT_LABEL(stage_shadow_receivers) /* PS2 0x00202F60 */
    .skip 0x2000
PORT_LABEL(actor_shadow_casters) /* PS2 0x00203F60 */
    .skip 0x800
    .balign 16
PORT_LABEL(model_slot_callbacks) /* PS2 0x0032EC70 */
    .skip 0x80
PORT_LABEL(stage_frame_backup_hooks) /* PS2 0x0032ECB0 */
    .skip 0x320
    .balign 16
PORT_LABEL(stage_init_table) /* PS2 0x0032F080 */
    .skip 0x320
PORT_LABEL(stage_update_table) /* PS2 0x0032F210 */
    .skip 0x320
PORT_LABEL(stage_draw_table) /* PS2 0x0032F3A0 */
    .skip 0x320
    .balign 16
PORT_LABEL(actor_step_modes) /* PS2 0x0032F550 */
    .skip 0x10
    .balign 16
PORT_LABEL(entity_start_steps) /* PS2 0x00330080 */
    .skip 0x220
    .balign 16
PORT_LABEL(D_003306D8) /* PS2 0x003306D8 */
    .skip 0x20
PORT_LABEL(D_003306E8) /* PS2 0x003306E8 */
    .skip 0x20
    .balign 16
PORT_LABEL(D_00330738) /* PS2 0x00330738 */
    .skip 0x1F0
PORT_LABEL(D_00330830) /* PS2 0x00330830 */
    .skip 0x1F0
PORT_LABEL(D_00330928) /* PS2 0x00330928 */
    .skip 0x20
PORT_LABEL(D_00330938) /* PS2 0x00330938 */
    .skip 0x10
    .balign 16
PORT_LABEL(ring_menu_state_handlers) /* PS2 0x00348340 */
    .skip 0x400
    .balign 16
PORT_LABEL(D_00349640) /* PS2 0x00349640 */
    .skip 0x80
PORT_LABEL(D_00349680) /* PS2 0x00349680 */
    .skip 0x80
    .balign 16
PORT_LABEL(spell_actor_hit_tests) /* PS2 0x0034BB20 */
    .skip 0x20
PORT_LABEL(D_0034BB30) /* PS2 0x0034BB30 */
    .skip 0x470
PORT_LABEL(spell_update_handlers) /* PS2 0x0034BD68 */
    .skip 0x470
PORT_LABEL(effect_spell_state_funcs) /* PS2 0x0034BFA0 */
    .skip 0x20
    .balign 16
PORT_LABEL(D_0034C0E0) /* PS2 0x0034C0E0 */
    .skip 0x20
PORT_LABEL(D_0034C0F0) /* PS2 0x0034C0F0 */
    .skip 0x20
PORT_LABEL(D_0034C100) /* PS2 0x0034C100 */
    .skip 0x20
PORT_LABEL(D_0034C110) /* PS2 0x0034C110 */
    .skip 0x20
PORT_LABEL(D_0034C120) /* PS2 0x0034C120 */
    .skip 0x20
PORT_LABEL(cluster_spell_bursts) /* PS2 0x0034C130 */
    .skip 0x20
PORT_LABEL(burst_orb_spell_bursts) /* PS2 0x0034C140 */
    .skip 0x20
PORT_LABEL(D_0034C150) /* PS2 0x0034C150 */
    .skip 0x30
PORT_LABEL(D_0034C168) /* PS2 0x0034C168 */
    .skip 0x10
PORT_LABEL(D_0034C170) /* PS2 0x0034C170 */
    .skip 0x20
PORT_LABEL(D_0034C180) /* PS2 0x0034C180 */
    .skip 0x20
PORT_LABEL(D_0034C190) /* PS2 0x0034C190 */
    .skip 0x20
PORT_LABEL(D_0034C1A0) /* PS2 0x0034C1A0 */
    .skip 0x10
PORT_LABEL(D_0034C1A8) /* PS2 0x0034C1A8 */
    .skip 0x20
PORT_LABEL(D_0034C1B8) /* PS2 0x0034C1B8 */
    .skip 0x10
PORT_LABEL(D_0034C1C0) /* PS2 0x0034C1C0 */
    .skip 0x20
PORT_LABEL(D_0034C1D0) /* PS2 0x0034C1D0 */
    .skip 0x10
PORT_LABEL(D_0034C1D8) /* PS2 0x0034C1D8 */
    .skip 0x20
PORT_LABEL(D_0034C1E8) /* PS2 0x0034C1E8 */
    .skip 0x20
PORT_LABEL(D_0034C1F8) /* PS2 0x0034C1F8 */
    .skip 0x20
PORT_LABEL(D_0034C208) /* PS2 0x0034C208 */
    .skip 0x20
PORT_LABEL(D_0034C218) /* PS2 0x0034C218 */
    .skip 0x20
PORT_LABEL(D_0034C228) /* PS2 0x0034C228 */
    .skip 0x10
PORT_LABEL(D_0034C230) /* PS2 0x0034C230 */
    .skip 0x10
PORT_LABEL(D_0034C238) /* PS2 0x0034C238 */
    .skip 0x30
PORT_LABEL(D_0034C250) /* PS2 0x0034C250 */
    .skip 0x30
PORT_LABEL(D_0034C268) /* PS2 0x0034C268 */
    .skip 0x20
PORT_LABEL(D_0034C278) /* PS2 0x0034C278 */
    .skip 0x30
PORT_LABEL(D_0034C290) /* PS2 0x0034C290 */
    .skip 0x20
PORT_LABEL(D_0034C2A0) /* PS2 0x0034C2A0 */
    .skip 0x20
PORT_LABEL(D_0034C2B0) /* PS2 0x0034C2B0 */
    .skip 0x20
PORT_LABEL(D_0034C2C0) /* PS2 0x0034C2C0 */
    .skip 0x10
PORT_LABEL(D_0034C2C8) /* PS2 0x0034C2C8 */
    .skip 0x20
PORT_LABEL(D_0034C2D8) /* PS2 0x0034C2D8 */
    .skip 0x30
PORT_LABEL(D_0034C2F0) /* PS2 0x0034C2F0 */
    .skip 0x20
PORT_LABEL(D_0034C300) /* PS2 0x0034C300 */
    .skip 0x20
    .balign 16
PORT_LABEL(spell_target_actors) /* PS2 0x0034C320 */
    .skip 0x800
PORT_LABEL(D_0034C720) /* PS2 0x0034C720 */
    .skip 0x20
PORT_LABEL(D_0034C730) /* PS2 0x0034C730 */
    .skip 0x20
PORT_LABEL(D_0034C740) /* PS2 0x0034C740 */
    .skip 0x20
PORT_LABEL(D_0034C750) /* PS2 0x0034C750 */
    .skip 0x20
PORT_LABEL(D_0034C760) /* PS2 0x0034C760 */
    .skip 0x30
PORT_LABEL(D_0034C778) /* PS2 0x0034C778 */
    .skip 0x20
PORT_LABEL(D_0034C788) /* PS2 0x0034C788 */
    .skip 0x10
PORT_LABEL(D_0034C790) /* PS2 0x0034C790 */
    .skip 0x20
PORT_LABEL(D_0034C7A0) /* PS2 0x0034C7A0 */
    .skip 0x10
PORT_LABEL(D_0034C7A8) /* PS2 0x0034C7A8 */
    .skip 0x20
PORT_LABEL(D_0034C7B8) /* PS2 0x0034C7B8 */
    .skip 0x30
    .balign 16
PORT_LABEL(D_0034C810) /* PS2 0x0034C810 */
    .skip 0x20
PORT_LABEL(D_0034C820) /* PS2 0x0034C820 */
    .skip 0x20
PORT_LABEL(D_0034C830) /* PS2 0x0034C830 */
    .skip 0x10
PORT_LABEL(D_0034C838) /* PS2 0x0034C838 */
    .skip 0x20
PORT_LABEL(D_0034C848) /* PS2 0x0034C848 */
    .skip 0x10
PORT_LABEL(D_0034C850) /* PS2 0x0034C850 */
    .skip 0x20
    .balign 16
PORT_LABEL(D_0034CA10) /* PS2 0x0034CA10 */
    .skip 0x320
PORT_LABEL(script_var_tables) /* PS2 0x0034CBA0 */
    .skip 0x200
PORT_LABEL(D_0034CCA0) /* PS2 0x0034CCA0 */
    .skip 0x320
PORT_LABEL(D_0034CE30) /* PS2 0x0034CE30 */
    .skip 0x320
    .balign 16
PORT_LABEL(memory_arena) /* PS2 0x0035B848 */
    .skip 0x8
    .balign 16
PORT_LABEL(equipped_model_buf) /* PS2 0x0035B864 */
    .skip 0x8
PORT_LABEL(tex_table_base_ptr) /* PS2 0x0035B868 */
    .skip 0x8
PORT_LABEL(memory_sub_cursor) /* PS2 0x0035B86C */
    .skip 0x8
PORT_LABEL(memory_pool_base) /* PS2 0x0035B870 */
    .skip 0x8
PORT_LABEL(common_archive_ptr) /* PS2 0x0035B874 */
    .skip 0x8
PORT_LABEL(memory_main_pool_addr) /* PS2 0x0035B878 */
    .skip 0x8
PORT_LABEL(tex_preload_cursor) /* PS2 0x0035B87C */
    .skip 0x8
PORT_LABEL(tex_preload_limit) /* PS2 0x0035B880 */
    .skip 0x8
PORT_LABEL(stage_asset_buf_a) /* PS2 0x0035B884 */
    .skip 0x8
PORT_LABEL(stage_asset_buf_b) /* PS2 0x0035B888 */
    .skip 0x8
PORT_LABEL(stage_asset_buf_c) /* PS2 0x0035B88C */
    .skip 0x8
    .balign 16
PORT_LABEL(stage_model_slots) /* PS2 0x0035B8A0 */
    .skip 0x8
PORT_LABEL(stage_prop_model_slots) /* PS2 0x0035B8A4 */
    .skip 0x8
PORT_LABEL(stage_actor_model_slots) /* PS2 0x0035B8A8 */
    .skip 0x8
PORT_LABEL(stage_item_model_slots) /* PS2 0x0035B8AC */
    .skip 0x8
    .balign 16
PORT_LABEL(stage_linked_model_slots) /* PS2 0x0035B8B8 */
    .skip 0x8
    .balign 16
PORT_LABEL(stage_actor_linked_slots) /* PS2 0x0035B8C0 */
    .skip 0x8
    .balign 16
PORT_LABEL(weapon_trail_frames) /* PS2 0x0035B8CC */
    .skip 0x8
PORT_LABEL(item_info_table) /* PS2 0x0035B8D0 */
    .skip 0x8
PORT_LABEL(actor_data_table) /* PS2 0x0035B8D4 */
    .skip 0x8
PORT_LABEL(menu_particle_pool) /* PS2 0x0035B8D8 */
    .skip 0x8
PORT_LABEL(spell_entry_table) /* PS2 0x0035B8DC */
    .skip 0x8
PORT_LABEL(spell_def_table) /* PS2 0x0035B8E0 */
    .skip 0x8
    .balign 16
PORT_LABEL(magic_info_table) /* PS2 0x0035B8E8 */
    .skip 0x8
PORT_LABEL(ring_info_table) /* PS2 0x0035B8EC */
    .skip 0x8
PORT_LABEL(stage_control) /* PS2 0x0035B8F0 */
    .skip 0x8
    .balign 16
PORT_LABEL(gif_packet_bufs) /* PS2 0x0035B920 */
    .skip 0x10
    .balign 16
PORT_LABEL(script_vm_current) /* PS2 0x0035C380 */
    .skip 0x8
    .balign 16
PORT_LABEL(bgm_driver_state) /* PS2 0x0035C4A8 */
    .skip 0x8
PORT_LABEL(bgm_pack_header) /* PS2 0x0035C4AC */
    .skip 0x8
    .balign 16
PORT_LABEL(bgm_driver_state_alt) /* PS2 0x0035C4C0 */
    .skip 0x8
PORT_LABEL(se_voice_scratch_ptr) /* PS2 0x0035C4C4 */
    .skip 0x8
    .balign 16
PORT_LABEL(ring_menu_buffer) /* PS2 0x0035C4E4 */
    .skip 0x8
    .balign 16
PORT_LABEL(ring_menu_list_entries) /* PS2 0x0035C4EC */
    .skip 0x8
    .balign 16
PORT_LABEL(ui_image_data) /* PS2 0x0035C500 */
    .skip 0x8
    .balign 16
PORT_LABEL(item_tex_state) /* PS2 0x0035C518 */
    .skip 0x8
    .balign 16
PORT_LABEL(item_font_map) /* PS2 0x0035C530 */
    .skip 0x8
    .balign 16
PORT_LABEL(item_font_data) /* PS2 0x0035C540 */
    .skip 0x8
    .balign 16
PORT_LABEL(D_0035C550) /* PS2 0x0035C550 */
    .skip 0x8
    .balign 16
PORT_LABEL(D_01ADCD30) /* PS2 0x01ADCD30 */
    .skip 0x1000
    .balign 16
PORT_LABEL(collision_actor_list) /* PS2 0x01ADDE60 */
    .skip 0x800
    .balign 16
PORT_LABEL(ui_image_headers) /* PS2 0x01ADE610 */
    .skip 0x400
    .balign 16
PORT_LABEL(forge_orb_slots) /* PS2 0x01ADE978 */
    .skip 0x30
PORT_END
