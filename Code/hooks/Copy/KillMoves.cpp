// A kill move on another game's actor in Skyrim (sync/copy/KillMoves decides): the pair yielded, the plain swing,
// (docs/re/systems/kill-moves.md).
#include <Bridges/SkyrimBridgeInternal.h>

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

void SkyrimBridge::AllowKillMoveDeath(const CopyActor& acCopy, bool aSet) noexcept
{
    BridgeTrail::Record("AllowKillMoveDeath", acCopy.FormId(), static_cast<uint32_t>(aSet));
    if (Actor* pActor = GetActor(acCopy.FormId()))
        ExtensionOf(*pActor)->DiesByClip.store(aSet, std::memory_order_release);
}

void SkyrimBridge::ActorDieBy(const OwnedActor& acOwn, uint32_t aKillerFormId) noexcept
{
    BridgeTrail::Record("ActorDieBy", acOwn.FormId(), aKillerFormId);
    Actor* pActor = GetActor(acOwn.FormId());
    if (!pActor || pActor->IsDead())
        return;
    // In its kill move as its clip's end would (38614, by its recorded killer); out of it by the holder's actor.
    if (pActor->IsInKillMove())
        pActor->EndKillMove();
    else
        pActor->KillImpl(GetActor(aKillerFormId), 100.f, true, false);
}
