#include <copy/Animation.h>

#include <actorstate/DeathActions.h>
#include <animation/ActorStateRules.h>
#include <animation/ActionTarget.h>
#include <animation/GraphStream.h>
#include <animation/IAnimationBody.h>
#include <animation/KnockReplay.h>
#include <animation/RemoteAnimationComponent.h>
#include <animation/ReplayState.h>
#include <animation/SpawnGraphStateComponent.h>
#include <characters/WaitingFor3D.h>
#include <copy/KillMoves.h>
#include <core/SessionIds.h>
#include <core/World.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>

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
                ActionTarget::FromNetwork(spawnAction);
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

    // Held off its stream for a pair: once no pair is left to start, it may ask for its sync point.
    void ReleaseStreamIfIdle() noexcept
    {
        if (Streams.Held(FormId) && std::ranges::none_of(Anim.TimePoints, [&](const ActionEvent& acAction) {
                return !acAction.TargetEventName.empty() && !ReplayState::EntersKillMove(acAction.EventName) && acAction.Tick <= Tick;
            }))
            Streams.PairPlayed(FormId);
    }

    // A due pair that is not a kill move (a paired idle). Played here only with this game's own actor.
    bool RunPair(const ActionEvent& acAction) noexcept
    {
        const uint32_t cPartnerId = acAction.TargetId;
        const bool cHere = Body.Exists(cPartnerId);
        // A kill move's victim half: its attacker's pair plays it.
        if (cHere && ReplayState::EntersKillMove(acAction.TargetEventName))
        {
            Anim.TimePoints.pop_front();
            MarkTaken(acAction);
            return true;
        }
        const auto cOwn = cHere && !Body.IsMount(cPartnerId) ? Actors.Own(cPartnerId) : std::nullopt;
        if (!cOwn)
        {
            TakeState(acAction);
            return true;
        }
        if (Body.InKillMove(cPartnerId))
        {
            Anim.TimePoints.pop_front();
            MarkTaken(acAction);
            return true;
        }
        if (CopyAnimation::StartLocalPair(Game, Copy, *cOwn, Anim, acAction, false) == CopyAnimation::PairStart::kWaiting)
            return false;
        Anim.TimePoints.pop_front();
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

CopyAnimation::PairStart CopyAnimation::StartLocalPair(World& aWorld, const CopyActor& acCopy, const OwnedActor& acOwn,
                                                       RemoteAnimationComponent& aAnim, const ActionEvent& acAction, bool aYieldIfBusy) noexcept
{
    auto& body = aWorld.ctx().at<IAnimationBody&>();
    auto& streams = aWorld.GetGraphStreams();
    if (streams.OnStream(acCopy.FormId()))
    {
        streams.HoldUntilPoint(acCopy.FormId(), acAction.Tick);
        return PairStart::kWaiting;
    }
    if (!body.GraphReady(acCopy.FormId()))
        return PairStart::kWaiting;
    if (aYieldIfBusy && body.InKillMove(acOwn.FormId()))
    {
        spdlog::debug("{:X}'s pair yields to {:X}'s '{}', the host's lock", acOwn.FormId(), acCopy.FormId(), acAction.EventName);
        body.YieldPair(acCopy, acOwn);
        return PairStart::kWaiting;
    }
    ActionEvent action = acAction;
    action.TargetId = acOwn.FormId();
    if (body.StartPair(acCopy, acOwn, action))
    {
        aAnim.LastRanAction = action;
        body.SetLatestAnimation(acCopy, action);
    }
    return PairStart::kDone;
}

// A copy's graph follows its owner's stream alone. What the stream does not do: its kill move (copy/KillMoves), and
// from its owner's actions a death, a knock-down or get-up, state flags, and a pair with this game's own actor.
void CopyAnimation::Update(World& aWorld, entt::entity aEntity, const uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, const uint64_t aTick) noexcept
{
    const auto cCopy = aWorld.ctx().at<IActorBridge&>().Copy(aFormId);
    if (!cCopy)
        return;

    CopyUpdate step{aWorld, aEntity, aFormId, aAnimationComponent, aTick, *cCopy};
    step.Body.DriveGraph(*cCopy);
    if (!step.LoadSpawnState())
        return;
    step.Streams.SetPlayback(aFormId, aTick);
    if (CopyKillMove::Update(aWorld, *cCopy, aAnimationComponent, aTick) == PairStart::kWaiting)
        return;
    step.ReleaseStreamIfIdle();

    while (!aAnimationComponent.TimePoints.empty() && aAnimationComponent.TimePoints.front().Tick <= aTick)
    {
        ActionEvent action = aAnimationComponent.TimePoints.front();
        ActionTarget::FromNetwork(action);
        if (!step.RunDueAction(action))
            return;
    }
}
