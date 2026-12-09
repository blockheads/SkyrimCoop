// A kill move on another game's actor in Skyrim (sync/copy/KillMoves decides): the pair yielded, the plain swing,
// the victim's queued kill (docs/re/systems/kill-moves.md).
#include <Bridges/SkyrimBridgeInternal.h>

bool SkyrimBridge::ActorKillQueued(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->KillQueued();
}

void SkyrimBridge::ActorYieldPair(const OwnedActor& acOwn, uint32_t aCopyFormId) noexcept
{
    BridgeTrail::Record("ActorYieldPair", acOwn.FormId(), aCopyFormId);
    Actor* pOwn = GetActor(acOwn.FormId());
    Actor* pCopy = GetActor(aCopyFormId);
    if (pOwn && pCopy)
        AnimationBody::YieldPair(World::Get(), pCopy, pOwn);
}

bool SkyrimBridge::ActorPerformPlainly(const OwnedActor& acActor, uint32_t aActionId) noexcept
{
    BridgeTrail::Record("ActorPerformPlainly", acActor.FormId(), aActionId);
    Actor* pActor = GetActor(acActor.FormId());
    return pActor && pActor->PerformPlainly(Cast<BGSAction>(TESForm::GetById(aActionId)));
}
