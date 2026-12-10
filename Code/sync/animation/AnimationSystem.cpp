#include <animation/AnimationSystem.h>

#include <actorstate/DeathActions.h>
#include <animation/ActorStateRules.h>
#include <animation/GraphStream.h>
#include <animation/IAnimationBody.h>
#include <animation/KnockReplay.h>
#include <animation/ReplayState.h>
#include <animation/SpawnGraphStateComponent.h>
#include <characters/WaitingFor3D.h>
#include <core/FormIds.h>
#include <core/SessionIds.h>
#include <core/World.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <properties/BusyService.h>

#include <Messages/MovementMessages.h>
#include <Wire/Buffer.h>

namespace
{
enum class DueAction : uint8_t
{
    kDeath,
    kPair,
    kGetUp,
    kKnock,
    kPlain,
};

DueAction Classify(const ActionEvent& acAction, IAnimationBody::Action aKind) noexcept
{
    if (DeathActions::IsDying(acAction.State1))
        return DueAction::kDeath;
    // Kill moves start from Busy(kKillMove); their queued action applies state flags only.
    if (!acAction.TargetEventName.empty() && !ReplayState::EntersKillMove(acAction.EventName))
        return DueAction::kPair;
    if (aKind == IAnimationBody::Action::kGetUp)
        return DueAction::kGetUp;
    if (aKind == IAnimationBody::Action::kRagdoll)
        return DueAction::kKnock;
    return DueAction::kPlain;
}

struct CopyUpdate
{
    World& Game;
    entt::entity Entity;
    uint32_t FormId;
    RemoteAnimationComponent& Anim;
    uint64_t Tick;
    IAnimationBody& Body;
    const IActorBridge& Actors;
    CopyActor Copy;
    GraphStreams& Streams;

    void MarkTaken(const ActionEvent& acAction) noexcept
    {
        Anim.LastRanAction = acAction;
        Body.SetLatestAnimation(Copy, acAction);
    }

    void TakeState(const ActionEvent& acAction) noexcept
    {
        Anim.TimePoints.pop_front();
        const auto cState = Body.StateOf(FormId);
        Body.SetState(Copy, {ActorStateRules::FromSnapshot1(acAction.StateAfter1, cState.Flags1),
                             ActorStateRules::FromSnapshot2(acAction.StateAfter2, cState.Flags2)});
        MarkTaken(acAction);
    }

    const Busy* DueKillMove() const noexcept
    {
        const uint32_t cActorId = Utils::GetSessionIdByFormId(FormId).value_or(0);
        const Busy* cpBusy = Game.ctx().at<BusyService>().Get(cActorId, Payloads::Busy::kKillMove);
        return cpBusy && cpBusy->Starter == cActorId && cpBusy->Tick <= Tick && cpBusy->Tick != Anim.LastKillMoveTick ? cpBusy : nullptr;
    }

    // A yielded pair: its clip has to leave before the pair that won can start.
    bool FinishYieldedPair() noexcept
    {
        uint8_t& pairStops = Body.PairStops(Copy);
        if (!pairStops)
            return true;
        --pairStops;
        const uint32_t cPlayer = Body.ClashPartner(FormId);
        if (ReplayState::ResendPairStop(1, Body.InKillMove(FormId), Body.InPairClip(FormId)))
            Body.StopPairClip(FormId);
        // A copy's bIsSynced outlasts its clip: only the local player's own clip holds the winner's pair back.
        if (Body.Exists(cPlayer) && ReplayState::ResendPairStop(1, Body.InKillMove(cPlayer), Body.InPairClip(cPlayer)))
        {
            Body.StopPairClip(cPlayer);
            if (pairStops)
                return false;
        }
        return true;
    }

    // A fresh copy starts in its owner's graph state; on the stream its sync point is newer so it takes state flags alone.
    bool LoadSpawnState() noexcept
    {
        const auto* pSpawn = Game.try_get<SpawnGraphStateComponent>(Entity);
        if (!pSpawn)
            return true;
        const bool cOnStream = Streams.OnStream(FormId);
        if (!cOnStream && (Game.all_of<WaitingFor3D>(Entity) || !Body.GraphReady(FormId)))
            return false;
        if (cOnStream ? Body.LoadGraphStateFlags(Copy, pSpawn->State) : Body.LoadGraphState(Copy, pSpawn->State))
        {
            if (!Anim.TimePoints.empty())
            {
                ActionEvent spawnAction = Anim.TimePoints.front();
                AnimationSystem::TargetFromNetwork(spawnAction);
                if (!cOnStream)
                    spdlog::debug("Copy {:X} starts in its owner's graph state; spawn action {:X} '{}' taken", FormId,
                                  spawnAction.ActionId, spawnAction.EventName);
                MarkTaken(spawnAction);
                Anim.TimePoints.pop_front();
            }
        }
        else if (!cOnStream)
            spdlog::warn("Copy {:X}: the owner's graph state did not load, replaying its last action", FormId);
        Game.remove<SpawnGraphStateComponent>(Entity);
        return true;
    }

    void PrepareStream() noexcept
    {
        Streams.SetPlayback(FormId, Tick);
        if (Streams.Held(FormId) && !DueKillMove() && std::ranges::none_of(Anim.TimePoints, [&](const ActionEvent& acAction) {
                return !acAction.TargetEventName.empty() && !ReplayState::EntersKillMove(acAction.EventName) && acAction.Tick <= Tick;
            }))
            Streams.PairPlayed(FormId);
    }

    // Busy(kKillMove) starts a kill move pair directly at its tick on the copy's playback clock.
    bool StartBusyKillMove() noexcept
    {
        const Busy* cpBusy = DueKillMove();
        if (!cpBusy)
            return true;
        const uint32_t cPartnerId = Utils::GetFormIdBySessionId(cpBusy->With);
        const bool cPartner = cPartnerId && Body.Exists(cPartnerId);
        if (cPartner && !Body.IsCopy(cPartnerId) && !Body.IsMount(cPartnerId))
        {
            if (Streams.OnStream(FormId))
            {
                Streams.HoldUntilPoint(FormId, cpBusy->Tick);
                return false;
            }
            if (!Body.GraphReady(FormId))
                return false;
            if (Body.InKillMove(cPartnerId))
            {
                spdlog::debug("{:X}'s pair yields to {:X}'s '{}', the host's busy", cPartnerId, FormId, cpBusy->Action.EventName);
                if (const auto cOwn = Actors.Own(cPartnerId))
                    Body.YieldPair(Copy, *cOwn);
                return false;
            }
            ActionEvent action = cpBusy->Action;
            action.TargetId = cPartnerId;
            if (const auto cOwn = Actors.Own(cPartnerId); cOwn && Body.StartPair(Copy, *cOwn, action))
                MarkTaken(action);
            Anim.LastKillMoveTick = cpBusy->Tick;
            return true;
        }
        if (cPartner)
        {
            Body.EnterKillMove(FormId, 0);
            Body.EnterKillMove(cPartnerId, FormId);
        }
        Anim.LastKillMoveTick = cpBusy->Tick;
        return true;
    }

    bool RunPair(const ActionEvent& acAction) noexcept
    {
        const uint32_t cPartnerId = acAction.TargetId;
        const bool cPartner = Body.Exists(cPartnerId);
        const ReplayState::PairInput cIn{
            ReplayState::EntersKillMove(acAction.TargetEventName),
            cPartner,
            cPartner && Body.IsCopy(cPartnerId),
            cPartner && Body.IsMount(cPartnerId),
            cPartner && Body.InKillMove(cPartnerId),
            Streams.OnStream(FormId),
            Body.GraphReady(FormId),
        };
        switch (ReplayState::DecidePair(cIn))
        {
        case ReplayState::PairStep::kSkip:
            Anim.TimePoints.pop_front();
            MarkTaken(acAction);
            return true;
        case ReplayState::PairStep::kHoldStream:
            Streams.HoldUntilPoint(FormId, acAction.Tick);
            return false;
        case ReplayState::PairStep::kWait:
            return false;
        case ReplayState::PairStep::kStartPair:
            if (const auto cOwn = Actors.Own(cPartnerId); cOwn && Body.StartPair(Copy, *cOwn, acAction))
                MarkTaken(acAction);
            Anim.TimePoints.pop_front();
            return true;
        case ReplayState::PairStep::kTake:
            TakeState(acAction);
            return true;
        }
        return true;
    }

    bool RunDueAction(const ActionEvent& acAction) noexcept
    {
        switch (Classify(acAction, Body.KindOf(acAction.ActionId)))
        {
        case DueAction::kDeath:
            if (!Body.IsDead(FormId))
            {
                spdlog::debug("Copy {:X} dies at its owner's death action {:X} '{}'", FormId, acAction.ActionId, acAction.EventName);
                Body.KillBesideGraph(Copy, acAction);
            }
            TakeState(acAction);
            return true;
        case DueAction::kGetUp:
            if (KnockReplay::StandsUp(Body.KnockState(FormId), true))
                Body.StandUp(Copy);
            TakeState(acAction);
            return true;
        case DueAction::kKnock:
            if (!Body.IsDead(FormId) && KnockReplay::GoesDown(Body.KnockState(FormId), true))
            {
                spdlog::debug("Copy {:X}: down with its owner's ragdoll action", FormId);
                Game.ctx().at<BodyService>().KnockDown(FormId);
            }
            TakeState(acAction);
            return true;
        case DueAction::kPlain:
            TakeState(acAction);
            return true;
        case DueAction::kPair:
            return RunPair(acAction);
        }
        return true;
    }
};
} // namespace

void AnimationSystem::Update(World& aWorld, entt::entity aEntity, const uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, const uint64_t aTick) noexcept
{
    auto& body = aWorld.ctx().at<IAnimationBody&>();
    const auto& cActors = aWorld.ctx().at<IActorBridge&>();
    const auto cCopy = cActors.Copy(aFormId);
    if (!cCopy)
        return;

    CopyUpdate step{aWorld, aEntity, aFormId, aAnimationComponent, aTick, body, cActors, *cCopy, aWorld.GetGraphStreams()};
    body.DriveGraph(*cCopy);
    if (!step.FinishYieldedPair() || !step.LoadSpawnState())
        return;
    step.PrepareStream();
    if (!step.StartBusyKillMove())
        return;

    while (!aAnimationComponent.TimePoints.empty() && aAnimationComponent.TimePoints.front().Tick <= aTick)
    {
        ActionEvent action = aAnimationComponent.TimePoints.front();
        TargetFromNetwork(action);
        if (!step.RunDueAction(action))
            return;
    }
}

void AnimationSystem::TargetToNetwork(ActionEvent& aAction) noexcept
{
    const auto cSessionId = Utils::GetSessionIdByFormId(aAction.TargetId);
    aAction.TargetActor = cSessionId ? *cSessionId + 1 : 0;
    if (cSessionId || (aAction.TargetId >> 24) == 0xFF)
        aAction.TargetId = 0;
}

void AnimationSystem::TargetFromNetwork(ActionEvent& aAction) noexcept
{
    if (aAction.TargetActor)
        aAction.TargetId = Utils::GetFormIdBySessionId(aAction.TargetActor - 1);
}

void AnimationSystem::Setup(World& aWorld, const entt::entity aEntity) noexcept
{
    aWorld.emplace_or_replace<RemoteAnimationComponent>(aEntity);
}

void AnimationSystem::Serialize(World& aWorld, ReferencesMoveRequest& aMovementSnapshot, LocalComponent& localComponent, LocalAnimationComponent& animationComponent, FormIdComponent& formIdComponent)
{
    const auto& cActors = aWorld.ctx().at<IActorBridge&>();
    const uint32_t cFormId = formIdComponent.Id;
    if (!cActors.ActorExists(cFormId))
        return;

    auto& update = aMovementSnapshot.Updates[localComponent.Id];
    auto& movement = update.UpdatedMovement;

    if (const uint32_t cCell = cActors.GetActorParentCellFormId(cFormId))
        movement.CellId = ToSession(cCell).value_or(GameId{});
    if (const uint32_t cWorldSpace = cActors.GetActorWorldSpaceFormId(cFormId))
        movement.WorldSpaceId = ToSession(cWorldSpace).value_or(GameId{});

    float x = 0.f, y = 0.f, z = 0.f;
    cActors.GetActorPosition(cFormId, x, y, z);
    movement.Position = {x, y, z};
    cActors.GetActorRotation(cFormId, x, y, z);
    movement.Rotation.x = x;
    movement.Rotation.y = z;

    movement.Direction = aWorld.ctx().at<IAnimationBody&>().Direction(cFormId);

    for (const auto& entry : animationComponent.Actions)
        update.ActionEvents.push_back(entry);
    if (auto latestAction = animationComponent.GetLatestAction())
        localComponent.CurrentAction = std::move(*latestAction);
    animationComponent.Actions.clear();
}

