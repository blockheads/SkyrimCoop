#pragma once

// Magic: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Magic/MagicTarget.h>
#include <Primitives.h>

struct ActiveEffect;
struct Actor;
struct BGSKeyword;
struct EffectSetting;
struct InvisibilityEffect;
struct MagicCaster;
struct MagicFavorites;
struct MagicItem;
struct MagicTarget;
struct SpellItem;
struct SpellSkillUsage;
struct ValueModifierEffect;
struct TESForm;
struct TESShout;
struct TESSpellList;

ENGINE_SIGNATURE(11412, float()); // Invisibility refraction at zero strength
ENGINE_SIGNATURE(11413, float()); // Invisibility refraction at full strength
ENGINE_SIGNATURE(11495, bool(SpellItem*, SpellSkillUsage&)); // SpellItem::GetSkillUsageData
ENGINE_SIGNATURE(14932, bool(TESSpellList*, TESShout*)); // TESSpellList::AddShout
ENGINE_SIGNATURE(14936, void(TESSpellList*, TESShout*, bool aKeepOrder)); // TESSpellList::RemoveShout
ENGINE_SIGNATURE(34050, void(ActiveEffect*)); // ActiveEffect::StopHitEffects
ENGINE_SIGNATURE(34053, void(ActiveEffect*, Actor* apCaster, MagicTarget* apTarget)); // ActiveEffect::CalculateDurationAndMagnitude
ENGINE_SIGNATURE(34061, void(ActiveEffect*, bool));
ENGINE_SIGNATURE(34062, void(ActiveEffect*, float aDelta, bool aForce)); // ActiveEffect::EvaluateEntryConditions
ENGINE_SIGNATURE(34065, void(ActiveEffect*)); // ActiveEffect::ApplyVisuals
ENGINE_SIGNATURE(34084, bool(ActiveEffect*)); // ActiveEffect::ShouldDispelOnDeath
ENGINE_SIGNATURE(34094, void(ActiveEffect*)); // ActiveEffect::StartHitEffects
ENGINE_SIGNATURE(34370, void(InvisibilityEffect*)); // InvisibilityEffect::Func21_34370
ENGINE_SIGNATURE(34402, void(MagicCaster*, SpellItem*, bool));
ENGINE_SIGNATURE(34408, void(MagicCaster*)); // MagicCaster::InterruptCast
ENGINE_SIGNATURE(34435, void(MagicCaster*)); // MagicCaster::FinishCast
ENGINE_SIGNATURE(34513, bool(MagicTarget*, MagicItem*)); // MagicItem::IsSpellTarget
ENGINE_SIGNATURE(34517, bool(MagicTarget*, EffectSetting*)); // MagicTarget::HasMagicEffect
ENGINE_SIGNATURE(34518, bool(MagicTarget*, BGSKeyword*, MagicItem**)); // MagicTarget::HasMagicEffectWithKeyword
ENGINE_SIGNATURE(34520, bool(MagicTarget*)); // MagicTarget::HasMagicEffectThatCausesDamage
ENGINE_SIGNATURE(34526, bool(MagicTarget*, MagicTarget::AddTargetData& arData));
ENGINE_SIGNATURE(34529, Actor*(MagicTarget*)); // MagicTarget::GetOwnerActor
ENGINE_SIGNATURE(34573, uint32_t(void*, ActiveEffect*)); // DispelEffectFunctor::Visit
ENGINE_SIGNATURE(34993, void(ActiveEffect*)); // SummonCreatureEffect::CreateSummon
ENGINE_SIGNATURE(35086, void(ActiveEffect*, Actor* apTarget, float aEffectValue, unsigned int unk1)); // ValueModifierEffect::Func32_35086
ENGINE_SIGNATURE(35088, float(ValueModifierEffect*, float aSeconds)); // applied fraction of a skill use
ENGINE_SIGNATURE(38795, GameList<ActiveEffect>*(MagicTarget*)); // MagicTarget::GetActiveEffectList
ENGINE_SIGNATURE(52004, void(MagicFavorites*, TESForm*));
ENGINE_SIGNATURE(52011, void(MagicFavorites*)); // MagicFavorites::PruneUnknown
