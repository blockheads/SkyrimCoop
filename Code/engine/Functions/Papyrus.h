#pragma once

// Papyrus: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Misc/BSScript.h>

namespace GuestScripts
{
struct DelayFunctor;
}
struct Actor;
struct AddItemFunctor;
struct BGSEncounterZone;
struct BSFixedString;
struct DeleteFunctor;
struct ItemFilter;
struct RemoveItemFunctor;
struct SetMotionTypeFunctor;
struct SkyrimVM;
struct TESForm;
struct TESNPC;
struct TESObjectREFR;
struct TESIdleForm;

ENGINE_SIGNATURE(53937, void(SkyrimVM*, float aSeconds, uint64_t aHandle, bool aOnce));
ENGINE_SIGNATURE(53938, void(SkyrimVM*, uint64_t aHandle));
ENGINE_SIGNATURE(53939, void(SkyrimVM*, float aHours, uint64_t aHandle, bool aOnce));
ENGINE_SIGNATURE(53940, void(SkyrimVM*, uint64_t aHandle));
ENGINE_SIGNATURE(54076, bool(const ItemFilter*, uint64_t)); // SkyrimVM__InventoryEventFilter__MatchesFilter
ENGINE_SIGNATURE(54680, Actor*(BSScript::IVirtualMachine*, uint32_t aStack, const Actor*)); // Actor.GetCombatTarget
ENGINE_SIGNATURE(54732, bool(BSScript::IVirtualMachine*, uint32_t, Actor*, TESIdleForm*)); // Actor.PlayIdle
ENGINE_SIGNATURE(54945, bool(BSScript::IVirtualMachine*, uint32_t aStack, const Actor*)); // Actor.IsInCombat
ENGINE_SIGNATURE(55744, BSScript::Variable*(GuestScripts::DelayFunctor*, BSScript::Variable*)); // SkyrimScript::CastFunctor::operator()
ENGINE_SIGNATURE(56095, BSScript::Variable*(AddItemFunctor*, BSScript::Variable*)); // AddItemFunctor::operator()
ENGINE_SIGNATURE(56098, BSScript::Variable*(RemoveItemFunctor*, BSScript::Variable*)); // RemoveItemFunctor::operator()
ENGINE_SIGNATURE(56101, BSScript::Variable*(GuestScripts::DelayFunctor*, BSScript::Variable*)); // SkyrimScript::MoveToFunctor::Func1_56101
ENGINE_SIGNATURE(56116, BSScript::Variable*(DeleteFunctor*, BSScript::Variable*)); // SkyrimScript::DeleteFunctor::operator()
ENGINE_SIGNATURE(56154, bool(BSScript::IVirtualMachine*, uint32_t aStack, TESObjectREFR*)); // ObjectReference.Delete
ENGINE_SIGNATURE(56166, int32_t(BSScript::IVirtualMachine*, uint32_t aStack, TESObjectREFR*, const BSFixedString&)); // ObjectReference.GetAnimationVariableInt
ENGINE_SIGNATURE(56177, uint32_t(BSScript::IVirtualMachine*, uint32_t aStack, TESObjectREFR*)); // ObjectReference.GetOpenState
ENGINE_SIGNATURE(56203, TESObjectREFR*(BSScript::IVirtualMachine*, uint32_t, TESObjectREFR*, TESForm*, uint32_t, bool, bool)); // ObjectReference.PlaceAtMe
ENGINE_SIGNATURE(56204, Actor*(BSScript::IVirtualMachine*, uint32_t, TESObjectREFR*, TESNPC*, uint32_t, BGSEncounterZone*)); // ObjectReference.PlaceActorAtMe
ENGINE_SIGNATURE(56215, void(BSScript::IVirtualMachine*, uint32_t aStack, TESObjectREFR*, TESObjectREFR* apTransferTo, bool aKeepOwnership, bool aRemoveQuestItems)); // ObjectReference.RemoveAllItems
ENGINE_SIGNATURE(56219, bool(BSScript::IVirtualMachine*, uint32_t aStack, TESObjectREFR*, TESObjectREFR* apTarget)); // ObjectReference.Reset
ENGINE_SIGNATURE(56332, void*(SetMotionTypeFunctor*, void*)); // SkyrimScript::SetMotionTypeFunctor::Run
