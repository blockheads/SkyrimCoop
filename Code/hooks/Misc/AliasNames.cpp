#include <Actor.h>
#include <BSCore/LockOrder.h>

#include <characters/ActorRenamedEvent.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <characters/DisplayNames.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <core/World.h>
#include <Functions/References.h>
#include <Functions/Misc.h>

// A quest alias's name on an actor: the host's game tells the others (HostService, docs/re/systems/names.md).
namespace
{
// RefAlias InitializeRef (24011) / ClearRef (24012): an alias put on or taken off an actor may rename it.
template <class TRun> void AliasOnReference(const uint32_t* apHandle, const TRun& acRun)
{
    Actor* pActor = apHandle ? Cast<Actor>(TESObjectREFR::GetByHandle(*apHandle)) : nullptr;
    const std::string cBefore = pActor ? pActor->GetDisplayFullName() : "";
    acRun();
    if (std::string after = pActor ? pActor->GetDisplayFullName() : ""; pActor && cBefore != after)
        World::Post(ActorRenamedEvent{pActor->formID, std::move(after)});
}

struct InitializeRefAlias : Hooks::Detour<24011>
{
    static void Hook(void* apAlias, const uint32_t* apHandle)
    {
        AliasOnReference(apHandle, [&] { Real(apAlias, apHandle); });
    }
};

struct ClearRefAlias : Hooks::Detour<24012>
{
    static void Hook(void* apAlias, const uint32_t* apHandle)
    {
        AliasOnReference(apHandle, [&] { Real(apAlias, apHandle); });
    }
};

// ExtraTextDisplayData::ClearCachedName (12769), from a stores-text alias's fill (25052): a custom name is only its
// cache, so it is kept (a copy's name from its owner: names.md).
struct ClearCachedName : Hooks::Detour<12769>
{
    static void Hook(ExtraTextDisplayData* apText)
    {
        if (apText && !DisplayNames::CacheClears(apText->pDisplayNameText != nullptr, apText->pOwnerQuest != nullptr, apText->iOwnerInstance))
            return;
        Real(apText);
    }
};

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<InitializeRefAlias>();
    Hooks::Install<ClearRefAlias>();
    Hooks::Install<ClearCachedName>();
    // Pass-through: the quest and alias locks the call takes are the engine's own order (lock-order.md).
    LockOrder::IgnoreFrames(Hooks::EntryOf<InitializeRefAlias>());
    LockOrder::IgnoreFrames(Hooks::EntryOf<ClearRefAlias>());
});
} // namespace
