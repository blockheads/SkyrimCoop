#include <FactionEvents.h>
#include <Actor.h>
#include <actorstate/FactionsChangeEvent.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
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
struct AddToFaction : Hooks::Detour<37686>
{
    static uint64_t Hook(Actor* apThis, TESFaction* apFaction, int8_t aRank)
    {
        const uint64_t cResult = Real(apThis, apFaction, aRank);
        Raise(apThis);
        return cResult;
    }
};

// Actor::RemoveFromFaction (37688): the console's and Papyrus's.
struct RemoveFromFaction : Hooks::Detour<37688>
{
    static uint64_t Hook(Actor* apThis, TESFaction* apFaction)
    {
        const uint64_t cResult = Real(apThis, apFaction);
        Raise(apThis);
        return cResult;
    }
};

// 37677 (ours: Actor::SetFactionRank): Papyrus SetFactionRank and AddToFaction, ModFactionRank, alias factions.
struct SetFactionRank : Hooks::Detour<37677>
{
    static void Hook(Actor* apThis, const TESFaction* apFaction, int8_t aRank)
    {
        Real(apThis, apFaction, aRank);
        Raise(apThis);
    }
};

// Character::SetCrimeFaction (37381).
struct SetCrimeFaction : Hooks::Detour<37381>
{
    static uint64_t Hook(Actor* apThis, TESFaction* apFaction)
    {
        const uint64_t cResult = Real(apThis, apFaction);
        Raise(apThis);
        return cResult;
    }
};

// Papyrus Actor.RemoveFromAllFactions (54735) clears the lists itself.
struct RemoveFromAllFactions : Hooks::Detour<54735>
{
    static uint64_t Hook(void* apVm, uint32_t aStackId, Actor* apActor)
    {
        const uint64_t cResult = Real(apVm, aStackId, apActor);
        Raise(apActor);
        return cResult;
    }
};

Hooks::Initializer s_factionHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<AddToFaction>();
        Hooks::Install<RemoveFromFaction>();
        Hooks::Install<SetFactionRank>();
        Hooks::Install<SetCrimeFaction>();
        Hooks::Install<RemoveFromAllFactions>();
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
