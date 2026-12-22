/* The records the game lays over one another (docs/MEMORY_LAYOUT.md): every view of ActorCtrl, Spell, Particle,
   ModelInstance and PlayerRenderWork has its pointers where the rule puts them and is no larger than the record it is
   laid over. Compiled with the game's code; there is nothing here to run. tools/layout_check.py compares the other
   fields with the PS2's. */
#include <stddef.h>

#include "common.h"
#include "actor.h"
#include "collision/collision_ai.h"
#include "core/core_w33_i.h"
#include "effect/effect_w31_g.h"
#include "effect/effect_w32_b.h"
#include "effect/effect_w33_e.h"
#include "effect/effect_w34_a.h"
#include "effect/effect_w34_c.h"
#include "effect/effect_w35_g.h"
#include "effect/effect_w36_a.h"
#include "enemy/enemy_act_b.h"
#include "enemy/enemy_w48_j.h"
#include "game/enemy.h"
#include "game_work.h"
#include "gfx/gfx_w28_h.h"
#include "particle.h"
#include "ring/ring_cast_b.h"
#include "ring/ring_cast_e.h"
#include "ring/ring_cast_k.h"
#include "ring/ring_w49_b.h"
#include "ui/ui_w34_j.h"

/* the PS2's sizes */
#define PS2_SIZE_ActorCtrl 0x180
#define PS2_SIZE_Spell 0xA0
#define PS2_SIZE_Particle 0x90
#define PS2_SIZE_ModelInstance 0x180
#define PS2_SIZE_PlayerRenderWork 0x200

#define POINTER_AT(record, view, field, ps2_offset)                                                                    \
    _Static_assert(offsetof(view, field) == PS2_SIZE_##record + 2 * (ps2_offset), #view "." #field)
#define VIEW_FITS(record, view) _Static_assert(sizeof(view) <= sizeof(record), #view " is larger than " #record)

/* ActorCtrl and the records laid over it */
POINTER_AT(ActorCtrl, ActorCtrl, actor, 0x0);
POINTER_AT(ActorCtrl, ActorCtrl, step_fn, 0xb8);
POINTER_AT(ActorCtrl, ActorCtrl, prev_step_fn, 0xbc);
POINTER_AT(ActorCtrl, ActorCtrl, on_update, 0xc0);
POINTER_AT(ActorCtrl, ActorCtrl, on_hit_a, 0xc4);
POINTER_AT(ActorCtrl, ActorCtrl, on_hit_b, 0xc8);
POINTER_AT(ActorCtrl, ActorCtrl, on_damage, 0xcc);
POINTER_AT(ActorCtrl, ActorCtrl, on_weapon_hit, 0xd0);
POINTER_AT(ActorCtrl, ActorCtrl, on_check_guard, 0xd4);
POINTER_AT(ActorCtrl, ActorCtrl, on_alert, 0xd8);
POINTER_AT(ActorCtrl, ActorCtrl, on_in_range, 0xdc);
POINTER_AT(ActorCtrl, ActorCtrl, unk_E0, 0xe0);
POINTER_AT(ActorCtrl, ActorCtrl, parent, 0xe8);
POINTER_AT(ActorCtrl, ActorCtrl, child, 0xec);
POINTER_AT(ActorCtrl, ActorCtrl, sibling, 0xf0);
POINTER_AT(ActorCtrl, ActorCtrl, unk_F8, 0xf8);
POINTER_AT(ActorCtrl, ActorCtrl, target_pos, 0x130);
POINTER_AT(ActorCtrl, ActorCtrl, target_rot, 0x134);
VIEW_FITS(ActorCtrl, ActorWorkCombat);
POINTER_AT(ActorCtrl, ActorWorkCombat, on_attack, 0x40);
POINTER_AT(ActorCtrl, ActorWorkCombat, on_defend, 0x44);
VIEW_FITS(ActorCtrl, ActorWorkPatrolBoss);
VIEW_FITS(ActorCtrl, ActorWorkAim);
VIEW_FITS(ActorCtrl, ActorWorkCallbacks);
POINTER_AT(ActorCtrl, ActorWorkCallbacks, cb_a, 0x38);
POINTER_AT(ActorCtrl, ActorWorkCallbacks, cb_b, 0x3c);
POINTER_AT(ActorCtrl, ActorWorkCallbacks, cb_c, 0x40);
VIEW_FITS(ActorCtrl, ActorWorkHover);
VIEW_FITS(ActorCtrl, ActorWorkWalk);
POINTER_AT(ActorCtrl, ActorWorkWalk, sub_handler, 0x4c);
VIEW_FITS(ActorCtrl, ActorWorkLinked);
POINTER_AT(ActorCtrl, ActorWorkLinked, link, 0x2c);
POINTER_AT(ActorCtrl, ActorWorkLinked, linked_ctrl, 0x4c);
VIEW_FITS(ActorCtrl, ActorWorkWyvernLand);
VIEW_FITS(ActorCtrl, ActorWorkAnchor);
POINTER_AT(ActorCtrl, ActorWorkAnchor, anchor_pos, 0x2c);
VIEW_FITS(ActorCtrl, ActorWorkSpawn);
VIEW_FITS(ActorCtrl, ActorWorkSpawnY);
VIEW_FITS(ActorCtrl, ActorWorkWingFlight);
VIEW_FITS(ActorCtrl, ActorWorkLinkedFx);
POINTER_AT(ActorCtrl, ActorWorkLinkedFx, linked, 0x2c);
VIEW_FITS(ActorCtrl, ActorWorkAction);
POINTER_AT(ActorCtrl, ActorWorkAction, action_fn, 0x2c);
POINTER_AT(ActorCtrl, ActorWorkAction, wing_action_fn, 0x44);
VIEW_FITS(ActorCtrl, ActorWorkBeam);
POINTER_AT(ActorCtrl, ActorWorkBeam, work48, 0x48);
VIEW_FITS(ActorCtrl, ActorWorkStalker);
VIEW_FITS(ActorCtrl, ActorWorkDodge);
VIEW_FITS(ActorCtrl, ActorWorkEffect);
POINTER_AT(ActorCtrl, ActorWorkEffect, effect, 0x14);
VIEW_FITS(ActorCtrl, ActorWorkOrb);
POINTER_AT(ActorCtrl, ActorWorkOrb, orb_fx, 0x48);
POINTER_AT(ActorCtrl, ActorWorkOrb, orb_pos, 0x4c);
VIEW_FITS(ActorCtrl, ActorWorkBoneFx);
POINTER_AT(ActorCtrl, ActorWorkBoneFx, primary_fx, 0x24);
POINTER_AT(ActorCtrl, ActorWorkBoneFx, aux_fx, 0x48);
VIEW_FITS(ActorCtrl, ActorWorkDebugMenu);
VIEW_FITS(ActorCtrl, ActorWorkDebugPlace);
VIEW_FITS(ActorCtrl, ActorWorkDebugAnim);
VIEW_FITS(ActorCtrl, ActorWorkStrafe);
VIEW_FITS(ActorCtrl, ActorWorkBeamOrigin);
POINTER_AT(ActorCtrl, ActorWorkBeamOrigin, beam_origin, 0x2c);
VIEW_FITS(ActorCtrl, ActorWorkWind);
VIEW_FITS(ActorCtrl, ActorAuxSfx);
VIEW_FITS(ActorCtrl, ActorAuxEvent);
POINTER_AT(ActorCtrl, ActorAuxEvent, event_fn, 0x164);
VIEW_FITS(ActorCtrl, ActorAuxParam);
VIEW_FITS(ActorCtrl, ActorWorkWyvern);
POINTER_AT(ActorCtrl, ActorWorkWyvern, action, 0x4c);
VIEW_FITS(ActorCtrl, RingCastETarget);
POINTER_AT(ActorCtrl, RingCastETarget, actor, 0x0);
VIEW_FITS(ActorCtrl, BoneFxSetCtrl);
POINTER_AT(ActorCtrl, BoneFxSetCtrl, actor, 0x0);
POINTER_AT(ActorCtrl, BoneFxSetCtrl, primary_fx, 0x24);
POINTER_AT(ActorCtrl, BoneFxSetCtrl, aux_fx, 0x48);
VIEW_FITS(ActorCtrl, GuardianEntityCtrl);
POINTER_AT(ActorCtrl, GuardianEntityCtrl, actor, 0x0);
VIEW_FITS(ActorCtrl, CoreW33IActorSlot);
POINTER_AT(ActorCtrl, CoreW33IActorSlot, actor, 0x0);

/* Spell and the records laid over it */
POINTER_AT(Spell, Spell, owner, 0x8);
POINTER_AT(Spell, Spell, target, 0x20);
POINTER_AT(Spell, Spell, attack, 0x70);
POINTER_AT(Spell, Spell, meta, 0x74);
VIEW_FITS(Spell, BoneFxHandle);
VIEW_FITS(Spell, SpellWorkVel);
POINTER_AT(Spell, SpellWorkVel, active_slot, 0x24);
VIEW_FITS(Spell, SpellWorkFall);
VIEW_FITS(Spell, SpellWorkScale);
VIEW_FITS(Spell, SpellWorkDrift);
VIEW_FITS(Spell, SpellWorkTimed);
POINTER_AT(Spell, SpellWorkTimed, active_slot, 0x24);
VIEW_FITS(Spell, SpellWorkEmit);
VIEW_FITS(Spell, SpellWorkMove);
POINTER_AT(Spell, SpellWorkMove, active_slot, 0x24);
POINTER_AT(Spell, SpellWorkMove, effect, 0x28);
VIEW_FITS(Spell, SpellWorkSeek);
VIEW_FITS(Spell, SpellWorkSphere);
VIEW_FITS(Spell, SpellWorkSpin);
VIEW_FITS(Spell, SpellWorkBank);
VIEW_FITS(Spell, SpellWorkSlot);
VIEW_FITS(Spell, SpellWorkFanBolt);
VIEW_FITS(Spell, SpellWorkSky);
POINTER_AT(Spell, SpellWorkSky, struck_target, 0x24);
VIEW_FITS(Spell, SpellWorkVortex);
VIEW_FITS(Spell, SpellWorkWave);
VIEW_FITS(Spell, SpellWorkBeam);
VIEW_FITS(Spell, SpellExtraHits);
VIEW_FITS(Spell, SpellExtraWords);
VIEW_FITS(Spell, SpellSparkEmitter);
VIEW_FITS(Spell, SpellEffectState);
POINTER_AT(Spell, SpellEffectState, effect, 0x18);
VIEW_FITS(Spell, SpellTargetSpell);
POINTER_AT(Spell, SpellTargetSpell, target_spell, 0x20);
VIEW_FITS(Spell, SpellTargetAny);
POINTER_AT(Spell, SpellTargetAny, target_any, 0x20);
VIEW_FITS(Spell, EffectW31GSpell);
POINTER_AT(Spell, EffectW31GSpell, owner, 0x8);
VIEW_FITS(Spell, EffectW32BSpell);
POINTER_AT(Spell, EffectW32BSpell, owner, 0x8);
VIEW_FITS(Spell, EffectW33ESpell);
POINTER_AT(Spell, EffectW33ESpell, owner, 0x8);
VIEW_FITS(Spell, EffectW34ASpell);
POINTER_AT(Spell, EffectW34ASpell, owner, 0x8);
POINTER_AT(Spell, EffectW34ASpell, meta, 0x74);
VIEW_FITS(Spell, EffectW34CSpell);
POINTER_AT(Spell, EffectW34CSpell, owner, 0x8);
POINTER_AT(Spell, EffectW34CSpell, meta, 0x74);
VIEW_FITS(Spell, EffectW35GSpell);
VIEW_FITS(Spell, EffectW36ASpell);
POINTER_AT(Spell, EffectW36ASpell, owner, 0x8);
VIEW_FITS(Spell, RingCastBSpell);
POINTER_AT(Spell, RingCastBSpell, target_actor, 0x20);
VIEW_FITS(Spell, RingCastETargetSpell);
POINTER_AT(Spell, RingCastETargetSpell, meta, 0x74);
VIEW_FITS(Spell, RingCastKSpell);
POINTER_AT(Spell, RingCastKSpell, owner, 0x8);
POINTER_AT(Spell, RingCastKSpell, target_actor, 0x20);
POINTER_AT(Spell, RingCastKSpell, active_slot, 0x24);
VIEW_FITS(Spell, RingW49BSpell);
POINTER_AT(Spell, RingW49BSpell, owner, 0x8);
VIEW_FITS(Spell, UiW34JSpell);
POINTER_AT(Spell, UiW34JSpell, owner, 0x8);

/* Particle and the records laid over it */
POINTER_AT(Particle, Particle, model, 0x4);
VIEW_FITS(Particle, ParticleWorkSprite);
VIEW_FITS(Particle, ParticleWorkMotion);
VIEW_FITS(Particle, ParticleWorkFade);
VIEW_FITS(Particle, ParticleWorkGoal);
VIEW_FITS(Particle, ParticleWorkDrop);
VIEW_FITS(Particle, ParticleWorkChain);
VIEW_FITS(Particle, ParticleWorkVelocity);
VIEW_FITS(Particle, ParticleWorkGrowSpin);
VIEW_FITS(Particle, ParticleWorkSwell);
VIEW_FITS(Particle, ParticleWorkRingBurst);
VIEW_FITS(Particle, ParticleWorkOrb);
VIEW_FITS(Particle, ParticleWorkFlyGrow);
VIEW_FITS(Particle, ParticleWorkBounce);
VIEW_FITS(Particle, ParticleWorkScatter);
VIEW_FITS(Particle, ParticleWorkOrbit);
VIEW_FITS(Particle, ParticleWorkFall);
VIEW_FITS(Particle, ParticleWorkScalePulse);
VIEW_FITS(Particle, ParticleWorkToss);
VIEW_FITS(Particle, ParticleWorkGlowRise);
VIEW_FITS(Particle, ParticleWorkInOut);
VIEW_FITS(Particle, ParticleWorkBolt);
VIEW_FITS(Particle, ParticleWorkSpiral);
VIEW_FITS(Particle, ParticleWorkDrift);
VIEW_FITS(Particle, ParticleWorkGlide);
VIEW_FITS(Particle, ParticleWorkSink);
VIEW_FITS(Particle, ParticleWorkVortex);
VIEW_FITS(Particle, ParticleWorkFlyDrop);
VIEW_FITS(Particle, ParticleWorkArcBolt);
VIEW_FITS(Particle, ParticleWorkFlyDir);
VIEW_FITS(Particle, ParticleWorkArch);
VIEW_FITS(Particle, ParticleWorkGrowRise);
VIEW_FITS(Particle, ParticleWorkPartCycle);
VIEW_FITS(Particle, ParticleWorkCircleSpot);
VIEW_FITS(Particle, ParticleWorkEmber);
VIEW_FITS(Particle, EnemyActBEffect);
POINTER_AT(Particle, EnemyActBEffect, model, 0x4);
VIEW_FITS(Particle, EnemyW48JParticle);
POINTER_AT(Particle, EnemyW48JParticle, model, 0x4);
VIEW_FITS(Particle, GfxW28HPartDraw);
POINTER_AT(Particle, GfxW28HPartDraw, hdr, 0x4);

/* ModelInstance and the records laid over it */
POINTER_AT(ModelInstance, ModelInstance, part_defs, 0x8);
POINTER_AT(ModelInstance, ModelInstance, ctrl, 0xc);
POINTER_AT(ModelInstance, ModelInstance, bones, 0xe0);
POINTER_AT(ModelInstance, ModelInstance, anim_bank, 0xe4);
POINTER_AT(ModelInstance, ModelInstance, omd_packet_end, 0xec);
POINTER_AT(ModelInstance, ModelInstance, omd_slots, 0xf0);
POINTER_AT(ModelInstance, ModelInstance, op2_extra, 0xf4);
POINTER_AT(ModelInstance, ModelInstance, hmd_data, 0xf8);
POINTER_AT(ModelInstance, ModelInstance, info, 0xfc);
POINTER_AT(ModelInstance, ModelInstance, vmd_data, 0x104);
POINTER_AT(ModelInstance, ModelInstance, data, 0x11c);
POINTER_AT(ModelInstance, ModelInstance, alt_packet_end, 0x134);
POINTER_AT(ModelInstance, ModelInstance, linked_model, 0x138);
POINTER_AT(ModelInstance, ModelInstance, sub_omd_slots, 0x13c);
POINTER_AT(ModelInstance, ModelInstance, point_light, 0x140);
POINTER_AT(ModelInstance, ModelInstance, sub_packet_end, 0x154);
VIEW_FITS(ModelInstance, GfxW28HPartHeader);
VIEW_FITS(ModelInstance, CoreW33IActor);

/* PlayerRenderWork and the records laid over it */
POINTER_AT(PlayerRenderWork, PlayerRenderWork, platform_actor, 0xd8);
POINTER_AT(PlayerRenderWork, PlayerRenderWork, interaction_target, 0xf8);
POINTER_AT(PlayerRenderWork, PlayerRenderWork, model_data, 0xfc);
