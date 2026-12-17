#pragma once
#include <Functions/Actor.h>
#include <Functions/Conditions.h>
#include <Functions/Misc.h>
#include <cstddef>

namespace Hooks
{
struct ConditionWalk
{
    alignas(void*) std::byte bytes[sizeof(void*) * 3]{};
};

struct SpatialCalls
{
    bool (*phase)(BGSScenePhase*, BGSScene*, uint32_t, Engine::SignatureOf<24304>*);
    bool (*beginList)(const TESCondition*, const ConditionCheckParams&, ConditionWalk&);
    bool (*endList)(const TESCondition*, bool, ConditionWalk&);
    bool (*command)(TESObjectREFR*, void*, void*, double*, ConditionCommand*);
    bool (*location)(TESObjectREFR*, TESObjectREFR*, void*, Engine::SignatureOf<21801>*);
    uint64_t (*poll)(SkyrimVM*, Engine::SignatureOf<54037>*);
    bool (*check)(Actor*, TESObjectREFR*, bool&, Engine::SignatureOf<53829>*);
    bool (*registration)(Actor*, TESObjectREFR*, BSScript::IVirtualMachine*, uint32_t, Engine::SignatureOf<53830>*);
};
void SetSpatialCalls(const SpatialCalls* apCalls);
} // namespace Hooks
