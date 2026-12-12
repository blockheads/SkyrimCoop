#pragma once

// Papyrus: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Misc/BSScript.h>

namespace GuestScripts
{
struct DelayFunctor;
}
struct ItemFilter;
struct SetMotionTypeFunctor;
struct TESObjectREFR;

ENGINE_SIGNATURE(54076, bool(const ItemFilter*, uint64_t)); // SkyrimVM__InventoryEventFilter__MatchesFilter
ENGINE_SIGNATURE(55744, BSScript::Variable*(GuestScripts::DelayFunctor*, BSScript::Variable*)); // SkyrimScript::CastFunctor::operator()
ENGINE_SIGNATURE(56095, BSScript::Variable*(GuestScripts::DelayFunctor*, BSScript::Variable*)); // SkyrimScript::AddItemFunctor::Func1_56095
ENGINE_SIGNATURE(56101, BSScript::Variable*(GuestScripts::DelayFunctor*, BSScript::Variable*)); // SkyrimScript::MoveToFunctor::Func1_56101
ENGINE_SIGNATURE(56154, bool(BSScript::IVirtualMachine*, uint32_t aStack, TESObjectREFR*)); // ObjectReference.Delete
ENGINE_SIGNATURE(56332, void*(SetMotionTypeFunctor*, void*)); // SkyrimScript::SetMotionTypeFunctor::Run
