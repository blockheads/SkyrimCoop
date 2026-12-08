#include <Actor.h>
#include <BSCore/LockOrder.h>

#include <characters/ActorRenamedEvent.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <DisplayNames.h>
#include <HookSwitch.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <core/World.h>
#include <Functions/References.h>
#include <Functions/Misc.h>

// A quest alias's name on an actor: the host's game tells the others (HostService, docs/re/systems/names.md).
namespace
{
using TAliasOnReference = Hooks::Trampoline<Engine::SignatureOf<24011>>; // 24012 has the same
TAliasOnReference RealInitializeRefAlias;
TAliasOnReference RealClearRefAlias;

void AliasOnReference(const TAliasOnReference& aOrig, void* apAlias, const uint32_t* apHandle)
{
    Actor* pActor = apHandle ? Cast<Actor>(TESObjectREFR::GetByHandle(*apHandle)) : nullptr;
    const std::string cBefore = pActor ? pActor->GetDisplayFullName() : "";
    aOrig(apAlias, apHandle);
    if (std::string after = pActor ? pActor->GetDisplayFullName() : ""; pActor && cBefore != after)
        World::Post(ActorRenamedEvent{pActor->formID, std::move(after)});
}

void HookInitializeRefAlias(void* apAlias, const uint32_t* apHandle)
{
    AliasOnReference(RealInitializeRefAlias, apAlias, apHandle);
}

void HookClearRefAlias(void* apAlias, const uint32_t* apHandle)
{
    AliasOnReference(RealClearRefAlias, apAlias, apHandle);
}

Hooks::TrampolineOf<12769> RealClearCachedName;

// ExtraTextDisplayData::ClearCachedName (12769), from a stores-text alias's fill (25052): a custom name is only its
// cache, so it is kept (a copy's name from its owner: names.md).
void HookClearCachedName(ExtraTextDisplayData* apText)
{
    if (apText && !DisplayNames::CacheClears(apText->pDisplayNameText != nullptr, apText->pOwnerQuest != nullptr, apText->iOwnerInstance))
        return;
    RealClearCachedName(apText);
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(24011, RealInitializeRefAlias, HookInitializeRefAlias);
    HOOK_ID(24012, RealClearRefAlias, HookClearRefAlias);
    HOOK_ID(12769, RealClearCachedName, HookClearCachedName);
    // Pass-through: the quest and alias locks the call takes are the engine's own order (lock-order.md).
    LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&HookInitializeRefAlias));
    LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&HookClearRefAlias));
});
} // namespace
