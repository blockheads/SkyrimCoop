#pragma once
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/Mounts.h>
#include <Functions/References.h>
#include <optional>

struct BSString;
namespace Hooks
{
// Installed once at startup. These callbacks are static entry points, including during shutdown.
struct MountCallbacks
{
    bool (*start)(Actor*, Actor*, Engine::SignatureOf<37905>*);
    bool (*prompt)(TESNPC*, TESObjectREFR*, BSString*, std::optional<bool>, Engine::SignatureOf<24716>*);
    void (*activate)(Actor*, TESObjectREFR*);
    void (*attached)(RefrInteraction*);
    uint64_t (*detach)(RefrInteraction*, bool, Engine::SignatureOf<41539>*);
    uint32_t (*seat)(RefrInteraction*, Actor**, Actor**, Engine::SignatureOf<40358>*);
    uint32_t (*result)(RefrInteraction*, bool, Engine::SignatureOf<40353>*);
    void (*controller)(const uint32_t*, const uint32_t*, NiAVObject*, NiTimeController*);
    void (*graphs)(BSAnimationGraphManager*, BSAnimationGraphManager**, GameArray<BSAnimationGraphChannel*>*, bool);
    bool (*read)();
    void (*done)();
};
void SetMountCallbacks(const MountCallbacks* apCallbacks);
} // namespace Hooks
