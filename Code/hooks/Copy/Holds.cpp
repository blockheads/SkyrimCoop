// An actor this game takes, in Skyrim (CharacterService::TakeOwnership decides).
#include <Bridges/SkyrimBridgeInternal.h>

#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>

// Its scripted deferred kill ends (40036), a kill it counted dropped. For a hold (aForHold) its fight stays its
// owners'.
void SkyrimBridge::ActorEndCopyKillHold(const OwnedActor& acOwn, bool aForHold) noexcept
{
    BridgeTrail::Record("ActorEndCopyKillHold", acOwn.FormId(), static_cast<uint32_t>(aForHold));
    Actor* pActor = GetActor(acOwn.FormId());
    if (!pActor)
        return;
    ExtensionOf(*pActor)->TakenForHold.store(aForHold, std::memory_order_release);
    // A death is its owner's word: a kill counted meanwhile is not queued for the player (40036).
    if (auto* pMiddle = pActor->currentProcess ? pActor->currentProcess->middleProcess : nullptr; pMiddle && pMiddle->deferredKill > 1)
        pMiddle->deferredKill = 1;
    pActor->EndDeferredKill();
}
