#include <CombatCalls.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <Combat/HitOwnership.h>
#include <ActorExtension.h>

void CombatCalls::HoldKill(Actor& aActor, bool aHold) noexcept
{
    ExtensionOf(aActor)->KillHeld.store(aHold, std::memory_order_relaxed);
    if (aHold)
    {
        aActor.StartDeferredKill();
        return;
    }
    // A death is its owner's word: a kill counted meanwhile is not queued for the player (40036).
    if (auto* pMiddle = aActor.currentProcess ? aActor.currentProcess->middleProcess : nullptr; pMiddle && pMiddle->deferredKill > 1)
        pMiddle->deferredKill = 1;
    aActor.EndDeferredKill();
}

void CombatCalls::KillBy(Actor& aActor, Actor* apKiller) noexcept
{
    if (ExtensionOf(aActor)->IsLocalPlayer())
        return;
    ExtensionOf(aActor)->PoseHeldUntil.store(0, std::memory_order_relaxed);
    CombatCalls::HoldKill(aActor, false);
    aActor.KillImpl(apKiller, 100.f, true, false);
}
