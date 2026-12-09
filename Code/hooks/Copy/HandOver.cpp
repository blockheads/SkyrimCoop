// An actor this game takes, in Skyrim (sync/copy/HandOver decides).
#include <Bridges/SkyrimBridgeInternal.h>

#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>

// Its scripted deferred kill ends (40036), a kill it counted dropped. For a claim (aForClaim) its fight stays its
// owners'.
void SkyrimBridge::ActorEndCopyKillHold(const OwnedActor& acOwn, bool aForClaim) noexcept
{
    BridgeTrail::Record("ActorEndCopyKillHold", acOwn.FormId(), static_cast<uint32_t>(aForClaim));
    Actor* pActor = GetActor(acOwn.FormId());
    if (!pActor)
        return;
    ExtensionOf(*pActor)->TakenForClaim.store(aForClaim, std::memory_order_release);
    // A death is its owner's word: a kill counted meanwhile is not queued for the player (40036).
    if (auto* pMiddle = pActor->currentProcess ? pActor->currentProcess->middleProcess : nullptr; pMiddle && pMiddle->deferredKill > 1)
        pMiddle->deferredKill = 1;
    pActor->EndDeferredKill();
}
