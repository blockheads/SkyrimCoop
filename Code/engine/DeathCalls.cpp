#include <DeathCalls.h>
#include <Forms/TESNPC.h>
#include <characters/ActorDeathChangeEvent.h>
#include <Combat/HitOwnership.h>
#include <core/World.h>
#include <ScopedSet.h>
#include <ActorExtension.h>

extern thread_local bool g_forceAnimation;

void DeathCalls::Kill(Actor& aActor) noexcept
{
    // Never this game's player; a player's copy dies as its owner did.
    const ActorExtension* pExtension = ExtensionOf(aActor);
    if (pExtension->IsLocalPlayer())
        return;

    aActor.EndDeferredKill();

    // TODO: these args are kind of bogus of course
    aActor.KillImpl(nullptr, 100.f, true, true);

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
    aActor.EndDeferredKill();
    {
        const ScopedSet cScope(g_forceAnimation, true);
        aActor.KillImpl(nullptr, 100.f, true, cRagdoll);
    }
    World::Post(DeathActionReplayedEvent{aActor.formID, acAction.Tick});
    return pExtension->LatestAnimation.FinishAttempt(acAction.ActionId, cAttempt);
}

void DeathCalls::KillBesideGraph(Actor& aActor, const ActionEvent& acAction) noexcept
{
    ActorExtension* pExtension = ExtensionOf(aActor);
    if (pExtension->IsLocalPlayer())
        return;
    pExtension->PoseHeldUntil.store(0, std::memory_order_relaxed);
    aActor.EndDeferredKill();
    aActor.KillImpl(nullptr, 100.f, true, SameName(acAction.EventName, "RagdollInstant"));
    World::Post(DeathActionReplayedEvent{aActor.formID, acAction.Tick});
}
