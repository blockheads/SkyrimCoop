#pragma once
#include <Functions/Actor.h>
#include <Functions/Mounts.h>
#include <Functions/References.h>

struct BSString;
namespace Hooks
{
// Installed once at startup. These callbacks are static entry points, including during shutdown.
struct MountCallbacks
{
    bool (*start)(Actor*, Actor*, Engine::SignatureOf<37905>*);
    bool (*offer)(TESObjectREFR*, BSString*);
    void (*activate)(Actor*, TESObjectREFR*);
    void (*attached)(RefrInteraction*);
    uint64_t (*detach)(RefrInteraction*, bool, Engine::SignatureOf<41539>*);
    uint32_t (*seat)(RefrInteraction*, Actor**, Actor**, Engine::SignatureOf<40358>*);
    void (*result)(RefrInteraction*, uint32_t);
    void (*controller)(NiAVObject*, NiTimeController*);
    void (*graphs)(BSAnimationGraphManager*, BSAnimationGraphManager**, GameArray<BSAnimationGraphChannel*>*, bool);
    void (*read)();
    void (*done)();
};
void SetMountCallbacks(const MountCallbacks* apCallbacks);
} // namespace Hooks
