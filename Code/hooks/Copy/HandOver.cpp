// An actor this game takes, in Skyrim (sync/copy/HandOver decides).
#include <Bridges/SkyrimBridgeInternal.h>

#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>

// Its scripted deferred kill ends (40036). For a claim (aForClaim) a kill it counted runs, credited to g_thePlayer
// (a blow struck before the grant), and its fight stays its owners'; else the kill is dropped.
void SkyrimBridge::ActorEndCopyKillHold(const OwnedActor& acOwn, bool aForClaim) noexcept
{
    BridgeTrail::Record("ActorEndCopyKillHold", acOwn.FormId(), static_cast<uint32_t>(aForClaim));
    Actor* pActor = GetActor(acOwn.FormId());
    if (!pActor)
        return;
    ExtensionOf(*pActor)->TakenForClaim.store(aForClaim, std::memory_order_release);
    // Taken back, a death is its owner's word: a kill counted meanwhile is not queued for the player (40036).
    if (auto* pMiddle = pActor->currentProcess ? pActor->currentProcess->middleProcess : nullptr; !aForClaim && pMiddle && pMiddle->deferredKill > 1)
        pMiddle->deferredKill = 1;
    pActor->EndDeferredKill();
}
