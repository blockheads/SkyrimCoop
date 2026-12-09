#include <DeathCalls.h>
#include <Forms/TESNPC.h>
#include <characters/ActorDeathChangeEvent.h>
#include <copy/KillMoves.h>
#include <Combat/HitOwnership.h>
#include <core/World.h>
#include <ScopedSet.h>
#include <ActorExtension.h>
#include <PlayerCharacter.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>

extern thread_local bool g_forceAnimation;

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

    // Papyrus kill will not go through if it is queued by a kill move
    /*
    PAPYRUS_FUNCTION(void, Actor, Kill, void*);
    s_pKill(&aActor, NULL);
    */
}

bool DeathCalls::KillWithDeathAction(Actor& aActor, const ActionEvent& acAction) noexcept
{
    ActorExtension* pExtension = ExtensionOf(aActor);
    if (pExtension->IsLocalPlayer())
        return false;

    // KillImpl (37896) performs the death animation, or RagdollInstant when told to ragdoll at once; a
    // copy's own actions are refused unless forced.
    const bool cRagdoll = SameName(acAction.EventName, "RagdollInstant");
    const auto cAttempt = pExtension->LatestAnimation.BeginAttempt();
    pExtension->PoseHeldUntil.store(0, std::memory_order_relaxed);
    Actor* pKiller = CopyKiller(aActor);
    aActor.EndDeferredKill();
    {
        const ScopedSet cScope(g_forceAnimation, true);
        aActor.KillImpl(pKiller, 100.f, true, cRagdoll);
    }
    World::Post(DeathActionReplayedEvent{aActor.formID, acAction.Tick});
    return pExtension->LatestAnimation.FinishAttempt(acAction.ActionId, cAttempt);
}

void DeathCalls::KillByClip(Actor& aActor) noexcept
{
    ExtensionOf(aActor)->DiesByClip.store(false, std::memory_order_release);
    Actor* pKiller = CopyKiller(aActor);
    // The counted kill is run here, not queued for the player as the hold ends (40036).
    if (auto* pMiddle = aActor.currentProcess ? aActor.currentProcess->middleProcess : nullptr)
        pMiddle->deferredKill = 1;
    aActor.EndDeferredKill();
    const ScopedSet cScope(g_forceAnimation, true);
    aActor.KillImpl(pKiller, 100.f, true, false);
    World::Post(CopyKilledByClipEvent{aActor.formID});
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
