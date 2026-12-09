#include <CombatCalls.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <Combat/HitOwnership.h>
#include <ActorExtension.h>

void CombatCalls::EndCopyKillHold(Actor& aActor, bool aForClaim) noexcept
{
    ExtensionOf(aActor)->TakenForClaim.store(aForClaim, std::memory_order_release);
    // Taken back, a death is its owner's word: a kill counted meanwhile is not queued for the player (40036).
    if (auto* pMiddle = aActor.currentProcess ? aActor.currentProcess->middleProcess : nullptr; !aForClaim && pMiddle && pMiddle->deferredKill > 1)
        pMiddle->deferredKill = 1;
    aActor.EndDeferredKill();
}
