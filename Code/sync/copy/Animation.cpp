#include <copy/Animation.h>

#include <actorstate/DeathActions.h>
#include <animation/ActorStateRules.h>
#include <animation/AnimationSystem.h>
#include <animation/GraphStream.h>
#include <animation/IAnimationBody.h>
#include <animation/KnockReplay.h>
#include <animation/RemoteAnimationComponent.h>
#include <animation/ReplayState.h>
#include <animation/SpawnGraphStateComponent.h>
#include <characters/WaitingFor3D.h>
#include <core/SessionIds.h>
#include <core/World.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <properties/BusyService.h>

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
    IActorBridge& Actors;
    CopyActor Copy;
    GraphStreams& Streams;

    CopyUpdate(World& aWorld, entt::entity aEntity, uint32_t aFormId, RemoteAnimationComponent& aAnim, uint64_t aTick, const CopyActor& acCopy) noexcept
        : Game(aWorld)
        , Entity(aEntity)
        , FormId(aFormId)
        , Anim(aAnim)
        , Tick(aTick)
        , Body(aWorld.ctx().at<IAnimationBody&>())
        , Actors(aWorld.ctx().at<IActorBridge&>())
        , Copy(acCopy)
        , Streams(aWorld.GetGraphStreams())
    {
    }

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

    [[nodiscard]] const Busy* DueKillMove() const noexcept
    {
        const uint32_t cActorId = Utils::GetSessionIdByFormId(FormId).value_or(0);
        const Busy* cpBusy = Game.ctx().at<BusyService>().Get(cActorId, Payloads::Busy::kKillMove);
        return cpBusy && cpBusy->Starter == cActorId && cpBusy->Tick <= Tick && cpBusy->Tick != Anim.LastKillMoveTick ? cpBusy : nullptr;
    }

    // Its kill move follows the host's Busy. The starter's copy, its tick due, enters with its partner's copy in one
    // frame, as the engine's one call does (39004); a pair with this game's own actor sets both itself (StartPair 32803).
    void FollowBusyKillMove() noexcept
    {
        const uint32_t cActorId = Utils::GetSessionIdByFormId(FormId).value_or(0);
        const Busy* cpBusy = Game.ctx().at<BusyService>().Get(cActorId, Payloads::Busy::kKillMove);
        const ActorStateFields cFields = Actors.GetActorStateFields(FormId);
        if (cFields.Dead)
            return;
        if (!cpBusy)
        {
            // Its end is its own KillMoveEnd (42871) while its pair plays; with no pair it is ended here.
            if (cFields.InKillMove && !cFields.InPair)
                Actors.CopyLeaveKillMove(Copy);
            return;
        }
        if (cpBusy->Starter != cActorId || cpBusy->Tick > Tick || cpBusy->Tick == Anim.KillMoveEnteredTick || !Actors.ActorHas3D(FormId))
            return;
        const uint32_t cPartnerId = Utils::GetFormIdBySessionId(cpBusy->With);
        if (cPartnerId && Actors.Own(cPartnerId))
            return;
        Anim.KillMoveEnteredTick = cpBusy->Tick;
        if (!cFields.InKillMove)
            Actors.CopyEnterKillMove(Copy, 0);
        const auto cPartner = cPartnerId ? Actors.Copy(cPartnerId) : std::nullopt;
        if (cPartner && !Actors.IsActorDead(cPartnerId) && !Body.InKillMove(cPartnerId))
            Actors.CopyEnterKillMove(*cPartner, FormId);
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

// A copy's graph follows its owner's stream alone. Its owner's actions are what the stream does not do: a death, a
// knock-down or get-up, state flags, and a pair with this game's own actor (StartPair 32803).
void CopyAnimation::Update(World& aWorld, entt::entity aEntity, const uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, const uint64_t aTick) noexcept
{
    const auto cCopy = aWorld.ctx().at<IActorBridge&>().Copy(aFormId);
    if (!cCopy)
        return;

    CopyUpdate step{aWorld, aEntity, aFormId, aAnimationComponent, aTick, *cCopy};
    step.Body.DriveGraph(*cCopy);
    if (!step.FinishYieldedPair() || !step.LoadSpawnState())
        return;
    step.PrepareStream();
    step.FollowBusyKillMove();
    if (!step.StartBusyKillMove())
        return;

    while (!aAnimationComponent.TimePoints.empty() && aAnimationComponent.TimePoints.front().Tick <= aTick)
    {
        ActionEvent action = aAnimationComponent.TimePoints.front();
        AnimationSystem::TargetFromNetwork(action);
        if (!step.RunDueAction(action))
            return;
    }
}
