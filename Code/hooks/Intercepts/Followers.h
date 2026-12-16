#pragma once
#include <Functions/Actor.h>
#include <Functions/Forms.h>

namespace Hooks
{
struct FollowerCallbacks
{
    void (*teammate)(Actor*, bool);
    void (*value)(ActorValueOwner*, uint32_t, float);
    void (*target)(PackageTarget*, uint32_t*, PackageContext*);
    bool (*sneak)(Actor*, bool);
    bool (*blockInventory)(TESObjectREFR*);
};

void SetFollowerCallbacks(FollowerCallbacks aCalls);
} // namespace Hooks
