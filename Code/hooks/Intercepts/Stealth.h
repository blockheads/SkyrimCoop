#pragma once
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>

namespace Hooks
{
struct StealthCallbacks
{
    void (*pass)(ActorKnowledge*, CrimeEngine::DetectionState*);
    bool (*noise)(TESObjectREFR*);
    bool (*highest)(Actor*, int32_t&, uint32_t&);
    bool (*lowest)(Actor*, float&);
    bool (*player)(TESObjectREFR*, bool);
    bool (*light)(void*, float&);
    bool (*skill)(ActorValueOwner*, float&);
    bool (*combat)(Actor*, Actor*, bool&);
    bool (*detection)(Actor*, Actor*, int32_t&);
};

void SetStealthCallbacks(StealthCallbacks aCallbacks);
} // namespace Hooks
