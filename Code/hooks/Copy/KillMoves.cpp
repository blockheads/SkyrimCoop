// A kill move on another game's actor in Skyrim (sync/copy/KillMoves decides): starting a host-granted pair,
// allowing clip death, and killing the real victim (docs/re/systems/kill-moves.md).
#include <ActorActions.h>
#include <Animation/TESActionData.h>
#include <Bridges/SkyrimBridgeInternal.h>
#include <Forms/BGSAction.h>
#include <Forms/TESIdleForm.h>

bool SkyrimBridge::ActorStartPair(const OwnedActor& acOwn, uint32_t aPartnerFormId, const ActionEvent& acAction) noexcept
{
    BridgeTrail::Record("ActorStartPair", acOwn.FormId(), aPartnerFormId);
    Actor* pActor = GetActor(acOwn.FormId());
    Actor* pTarget = GetActor(aPartnerFormId);
    if (!pActor || !pTarget)
        return false;
    auto* pAction = Cast<BGSAction>(TESForm::GetById(acAction.ActionId));
    TESActionData actionData(acAction.Type & 0x3, pActor, pAction, pTarget);
    actionData.eventName.Set(acAction.EventName.c_str());
    actionData.targetEventName.Set(acAction.TargetEventName.c_str());
    actionData.idleForm = Cast<TESIdleForm>(TESForm::GetById(acAction.IdleId));
    actionData.someFlag = ((acAction.Type & 0x4) != 0) ? 1 : 0;
    if (acAction.GraphRandom)
        pActor->SetGraphRandom(acAction.GraphRandom);
    return ActorActions::PerformGrantedPair(&actionData);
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
