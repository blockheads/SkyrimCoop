#include <DeathCalls.h>
#include <Forms/TESNPC.h>
#include <characters/ActorDeathChangeEvent.h>
#include <Combat/HitOwnership.h>
#include <core/World.h>
#include <ActorExtension.h>
#include <PlayerCharacter.h>

namespace
{
// A copy's death credits the killer recorded on it (+0x108: 38613, 37316, its owner's death), as 38614 does; none for
// a player's copy or this game's player (its kill was its owner's game's). Read before EndDeferredKill (40036 writes it).
Actor* CopyKiller(Actor& aActor) noexcept
{
    if (ExtensionOf(aActor)->IsOtherPlayer())
        return nullptr;
    Actor* pKiller = Cast<Actor>(TESObjectREFR::GetByHandle(aActor.killerHandle));
    return pKiller != PlayerCharacter::Get() ? pKiller : nullptr;
}
} // namespace

void DeathCalls::Kill(Actor& aActor) noexcept
{
    // Never this game's player; a player's copy dies as its owner did.
    const ActorExtension* pExtension = ExtensionOf(aActor);
    if (pExtension->IsLocalPlayer())
        return;

    Actor* pKiller = CopyKiller(aActor);
    aActor.EndDeferredKill();

    // TODO: these args are kind of bogus of course
    aActor.KillImpl(pKiller, 100.f, true, true);
}

void DeathCalls::KillBesideGraph(Actor& aActor, const ActionEvent& acAction) noexcept
{
    ActorExtension* pExtension = ExtensionOf(aActor);
    if (pExtension->IsLocalPlayer())
        return;
    pExtension->PoseHeldUntil.store(0, std::memory_order_relaxed);
    Actor* pKiller = CopyKiller(aActor);
    aActor.EndDeferredKill();
    aActor.KillImpl(pKiller, 100.f, true, SameName(acAction.EventName, "RagdollInstant"));
    World::Post(DeathActionReplayedEvent{aActor.formID, acAction.Tick});
}
