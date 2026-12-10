#include <Bridges/AnimationBody.h>
#include <animation/GraphStream.h>

#include <Animation/TESActionData.h>
#include <ActorActions.h>
#include <core/Counters.h>

#include <References.h>
#include <animation/KnockReplay.h>
#include <physics/BodyService.h>
#include <animation/ActorStateRules.h>
#include <animation/ReplayState.h>
#include <Camera/VATS.h>

#include <PlayerCharacter.h>
#include <Forms/BGSAction.h>
#include <Forms/TESIdleForm.h>
#include <AI/AIProcess.h>
#include <AI/KnockState.h>
#include <Misc/MiddleProcess.h>

#include <Messages/MovementMessages.h>

#include <animation/LocalAnimationComponent.h>
#include <animation/RemoteAnimationComponent.h>
#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <characters/WaitingFor3D.h>
#include <animation/SpawnGraphStateComponent.h>
#include <core/World.h>
#include <Utils.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <DefaultObjectManager.h>
#include <RTTI.h>
#include <Wire/Buffer.h>
#include <core/FormIds.h>
#include <DeathCalls.h>
#include <AnimationCalls.h>
#include <ActorExtension.h>

namespace
{
// What KillImpl performs.
bool IsDeathAction(uint32_t aActionId) noexcept
{
    const auto& objects = DefaultObjectManager::Get();
    for (const BGSAction* pAction : {objects.actionDeath, objects.actionDeathWait})
        if (pAction && pAction->formID == aActionId)
            return true;
    return false;
}

Actor* ActorOf(uint32_t aFormId) noexcept
{
    return Cast<Actor>(TESForm::GetById(aFormId));
}
} // namespace

extern thread_local const char* g_animErrorCode;

void AnimationBody::YieldPair(World& aWorld, Actor* apCopy, Actor* apOwn) noexcept
{
    apCopy->EndPairs();
    apCopy->EndKillMove();
    apOwn->EndPairs();
    apOwn->EndKillMove();
    ExtensionOf(*apCopy)->ClashPartner = apOwn->formID;
    ExtensionOf(*apCopy)->PairStops = ReplayState::cClashStopUpdates;
    ExtensionOf(*apOwn)->ClashUntil = aWorld.GetFrameTick() + ReplayState::cClashGuardMs;
    // The kill cam of the swing that lost: left running, its end cuts the winner's pair short.
    if (auto* pVats = VATS::Get(); apOwn == PlayerCharacter::Get() && pVats && pVats->mode == VATS::kKillCam)
        pVats->End();
}

bool AnimationBody::Exists(uint32_t aFormId) const noexcept
{
    return ActorOf(aFormId) != nullptr;
}

bool AnimationBody::IsDead(uint32_t aFormId) const noexcept
{
    return ActorOf(aFormId)->IsDead();
}

bool AnimationBody::IsCopy(uint32_t aFormId) const noexcept
{
    return ExtensionOf(*ActorOf(aFormId))->IsCopy();
}

bool AnimationBody::IsMount(uint32_t aFormId) const noexcept
{
    return ActorOf(aFormId)->IsMount();
}

bool AnimationBody::InKillMove(uint32_t aFormId) const noexcept
{
    return ActorOf(aFormId)->IsInKillMove();
}

bool AnimationBody::InPairClip(uint32_t aFormId) const noexcept
{
    return ActorOf(aFormId)->InPairClip();
}

bool AnimationBody::GraphReady(uint32_t aFormId) const noexcept
{
    return EngineVirtual(ActorOf(aFormId)->animationGraphHolder).IsReady();
}

uint8_t AnimationBody::KnockState(uint32_t aFormId) const noexcept
{
    return ActorOf(aFormId)->actorState.GetKnockState();
}

IAnimationBody::State AnimationBody::StateOf(uint32_t aFormId) const noexcept
{
    const auto& cState = ActorOf(aFormId)->actorState;
    return {cState.flags1, cState.flags2};
}

float AnimationBody::Direction(uint32_t aFormId) const noexcept
{
    const Actor* pActor = ActorOf(aFormId);
    return pActor->currentProcess && pActor->currentProcess->middleProcess ? pActor->currentProcess->middleProcess->direction : 0.f;
}

IAnimationBody::Action AnimationBody::KindOf(uint32_t aActionId) const noexcept
{
    if (IsDeathAction(aActionId))
        return Action::kDeath;
    const auto cIs = [&](auto aObject) {
        const auto* pAction = DefaultObjectManager::GetObject(aObject);
        return pAction && pAction->formID == aActionId;
    };
    return cIs(DefaultObjectManager::kActionGetUp) ? Action::kGetUp : cIs(DefaultObjectManager::kActionRagdoll) ? Action::kRagdoll : Action::kOther;
}

uint8_t& AnimationBody::PairStops(const CopyActor& acCopy) noexcept
{
    return ExtensionOf(*ActorOf(acCopy.FormId()))->PairStops;
}

uint32_t AnimationBody::ClashPartner(uint32_t aFormId) const noexcept
{
    return ExtensionOf(*ActorOf(aFormId))->ClashPartner;
}

void AnimationBody::DriveGraph(const CopyActor& acCopy) noexcept
{
    ActorOf(acCopy.FormId())->flags2 |= Actor::kForceAnimGraphUpdate;
}

void AnimationBody::SetState(const CopyActor& acCopy, State aState) noexcept
{
    auto& state = ActorOf(acCopy.FormId())->actorState;
    state.flags1 = aState.Flags1;
    state.flags2 = aState.Flags2;
}

void AnimationBody::SetLatestAnimation(const CopyActor& acCopy, const ActionEvent& acAction) noexcept
{
    ExtensionOf(*ActorOf(acCopy.FormId()))->LatestAnimation.Write(acAction);
}

bool AnimationBody::LoadGraphStateFlags(const CopyActor& acCopy, const std::string& acState) noexcept
{
    return AnimationCalls::LoadGraphStateFlags(*ActorOf(acCopy.FormId()), acState);
}

bool AnimationBody::LoadGraphState(const CopyActor& acCopy, const std::string& acState) noexcept
{
    return AnimationCalls::LoadAnimationGraphState(*ActorOf(acCopy.FormId()), acState);
}

bool AnimationBody::StartPair(const CopyActor& acCopy, const OwnedActor& acOwn, const ActionEvent& acAction) noexcept
{
    Actor* pActor = ActorOf(acCopy.FormId());
    Actor* pTarget = ActorOf(acOwn.FormId());
    if (!pActor || !pTarget)
        return false;
    const auto pAction = Cast<BGSAction>(TESForm::GetById(acAction.ActionId));
    const uint32_t cPreviousFlags1 = pActor->actorState.flags1;
    const uint32_t cPreviousFlags2 = pActor->actorState.flags2;
    pActor->actorState.flags1 = ActorStateRules::FromSnapshot1(acAction.State1, cPreviousFlags1);
    pActor->actorState.flags2 = ActorStateRules::FromSnapshot2(acAction.State2, cPreviousFlags2);

    TESActionData actionData(acAction.Type & 0x3, pActor, pAction, pTarget);
    actionData.eventName.Set(acAction.EventName.c_str());
    actionData.targetEventName.Set(acAction.TargetEventName.c_str());
    actionData.idleForm = Cast<TESIdleForm>(TESForm::GetById(acAction.IdleId));
    actionData.someFlag = ((acAction.Type & 0x4) != 0) ? 1 : 0;
    if (acAction.GraphRandom)
        pActor->SetGraphRandom(acAction.GraphRandom);

    const bool cTaken = ActorActions::Force(&actionData);
    if (!cTaken)
    {
        pActor->actorState.flags1 = cPreviousFlags1;
        pActor->actorState.flags2 = cPreviousFlags2;
    }
    return cTaken;
}

void AnimationBody::StopPairClip(uint32_t aFormId) noexcept
{
    ActorOf(aFormId)->StopPairClip();
}

void AnimationBody::EnterKillMove(uint32_t aFormId, uint32_t aKiller) noexcept
{
    ActorOf(aFormId)->EnterKillMove(aKiller ? ActorOf(aKiller) : nullptr);
}

void AnimationBody::YieldPair(const CopyActor& acCopy, const OwnedActor& acOwn) noexcept
{
    YieldPair(World::Get(), ActorOf(acCopy.FormId()), ActorOf(acOwn.FormId()));
}

void AnimationBody::KillBesideGraph(const CopyActor& acCopy, const ActionEvent& acAction) noexcept
{
    DeathCalls::KillBesideGraph(*ActorOf(acCopy.FormId()), acAction);
}

void AnimationBody::StandUp(const CopyActor& acCopy) noexcept
{
    Actor* pActor = ActorOf(acCopy.FormId());
    PrepareCopyGetUp(*pActor);
    pActor->actorState.flags1 = (pActor->actorState.flags1 & ~ActorState::kKnockMask) | (5u << 25);
}
