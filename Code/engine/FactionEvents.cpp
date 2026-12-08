#include <FactionEvents.h>
#include <Actor.h>
#include <actorstate/FactionsChangeEvent.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <core/World.h>

#include <atomic>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>

namespace FactionEvents
{
namespace
{
std::atomic<uint32_t> s_users{0};

void Raise(const Actor* apActor) noexcept
{
    if (apActor && s_users.load(std::memory_order_relaxed))
        World::Post(FactionsChangeEvent{apActor->formID});
}

// Each writes the base's faction list (a unique actor) or the reference's ExtraFactionChanges, which GetFactions reads.

// Actor::AddToFaction (37686): the console's AddToFaction.
Hooks::TrampolineOf<37686> RealAddToFaction;

uint64_t HookAddToFaction(Actor* apThis, TESFaction* apFaction, int8_t aRank)
{
    const uint64_t cResult = RealAddToFaction(apThis, apFaction, aRank);
    Raise(apThis);
    return cResult;
}

// Actor::RemoveFromFaction (37688): the console's and Papyrus's.
Hooks::TrampolineOf<37688> RealRemoveFromFaction;

uint64_t HookRemoveFromFaction(Actor* apThis, TESFaction* apFaction)
{
    const uint64_t cResult = RealRemoveFromFaction(apThis, apFaction);
    Raise(apThis);
    return cResult;
}

// 37677 (ours: Actor::SetFactionRank): Papyrus SetFactionRank and AddToFaction, ModFactionRank, alias factions.
Hooks::TrampolineOf<37677> RealSetFactionRank;

void HookSetFactionRank(Actor* apThis, const TESFaction* apFaction, int8_t aRank)
{
    RealSetFactionRank(apThis, apFaction, aRank);
    Raise(apThis);
}

// Character::SetCrimeFaction (37381).
Hooks::TrampolineOf<37381> RealSetCrimeFaction;

uint64_t HookSetCrimeFaction(Actor* apThis, TESFaction* apFaction)
{
    const uint64_t cResult = RealSetCrimeFaction(apThis, apFaction);
    Raise(apThis);
    return cResult;
}

// Papyrus Actor.RemoveFromAllFactions (54735) clears the lists itself.
Hooks::TrampolineOf<54735> RealRemoveFromAllFactions;

uint64_t HookRemoveFromAllFactions(void* apVm, uint32_t aStackId, Actor* apActor)
{
    const uint64_t cResult = RealRemoveFromAllFactions(apVm, aStackId, apActor);
    Raise(apActor);
    return cResult;
}

Hooks::Initializer s_factionHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(37686, RealAddToFaction, HookAddToFaction);
        HOOK_ID(37688, RealRemoveFromFaction, HookRemoveFromFaction);
        HOOK_ID(37677, RealSetFactionRank, HookSetFactionRank);
        HOOK_ID(37381, RealSetCrimeFaction, HookSetCrimeFaction);
        HOOK_ID(54735, RealRemoveFromAllFactions, HookRemoveFromAllFactions);
    });
} // namespace

void Start() noexcept
{
    ++s_users;
}

void Stop() noexcept
{
    if (s_users)
        --s_users;
}
} // namespace FactionEvents
