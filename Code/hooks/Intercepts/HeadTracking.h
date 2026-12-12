#pragma once
#include <Functions/Actor.h>
#include <Functions/References.h>

namespace Hooks
{
struct TrackingCallbacks
{
    void (*process)(Actor*, float, NiAVObject*, Engine::SignatureOf<38009>*);
    void (*ambient)(Actor*, TESObjectREFR*&, Engine::SignatureOf<38012>*);
    void (*selected)(uint32_t);
    bool (*ask)(Actor*);
    bool (*path)(Actor*, NiPoint3*);
    bool (*controller)(AIProcess*);
};

void SetTrackingCallbacks(TrackingCallbacks aCallbacks);
} // namespace Hooks
