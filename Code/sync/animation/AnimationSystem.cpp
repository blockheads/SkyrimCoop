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
    if (!acAction.TargetEventName.empty())
        return DueAction::kPair;
    if (aKind == IAnimationBody::Action::kGetUp)
        return DueAction::kGetUp;
    if (aKind == IAnimationBody::Action::kRagdoll)
        return DueAction::kKnock;
    return DueAction::kPlain;
}
} // namespace

void AnimationSystem::Update(World& aWorld, entt::entity aEntity, const uint32_t aFormId, RemoteAnimationComponent& aAnimationComponent, const uint64_t aTick) noexcept
{
    auto& body = aWorld.ctx().at<IAnimationBody&>();
    const auto& cActors = aWorld.ctx().at<IActorBridge&>();
    const auto cCopy = cActors.Copy(aFormId);
    if (!cCopy)
    {
        if (body.Exists(aFormId))
            spdlog::debug("Animation: {:X} is not a copy, its owner's actions not replayed", aFormId);
        return;
    }
    auto& actions = aAnimationComponent.TimePoints;
    const auto cTaken = [&](const ActionEvent& acAction) {
        aAnimationComponent.LastRanAction = acAction;
        body.SetLatestAnimation(*cCopy, acAction);
    };
    const auto cPop = [&] { actions.pop_front(); };

    body.DriveGraph(*cCopy);

    // A yielded pair: its clip has to leave before the pair that won can start.
    if (uint8_t& pairStops = body.PairStops(*cCopy); pairStops)
    {
        --pairStops;
        const uint32_t cPlayer = body.ClashPartner(aFormId);
        if (ReplayState::ResendPairStop(1, body.InKillMove(aFormId), body.InPairClip(aFormId)))
            body.StopPairClip(aFormId);
        // A copy's bIsSynced outlasts its clip: only the local player's own clip holds the winner's pair back.
        if (body.Exists(cPlayer) && ReplayState::ResendPairStop(1, body.InKillMove(cPlayer), body.InPairClip(cPlayer)))
        {
            body.StopPairClip(cPlayer);
            if (pairStops)
                return;
        }
    }

    // A fresh copy starts in its owner's graph state; the queue waits for it. On the stream, its sync point is newer:
    // it takes that state's actor state alone (a sit state its owner's procedure set, with no action), and its
    // spawn action is taken as off it.
    auto& streams = aWorld.GetGraphStreams();
    if (const auto* pSpawn = aWorld.try_get<SpawnGraphStateComponent>(aEntity))
    {
        const bool cOnStream = streams.OnStream(aFormId);
        if (!cOnStream && (aWorld.all_of<WaitingFor3D>(aEntity) || !body.GraphReady(aFormId)))
            return;
        if (cOnStream ? body.LoadGraphStateFlags(*cCopy, pSpawn->State) : body.LoadGraphState(*cCopy, pSpawn->State))
        {
            // The state holds the spawn action's result: it is taken, not replayed.
            if (!actions.empty())
            {
                ActionEvent spawnAction = actions.front();
                TargetFromNetwork(spawnAction);
                if (!cOnStream)
                {
                    spdlog::debug("Copy {:X} starts in its owner's graph state; spawn action {:X} '{}' taken", aFormId, spawnAction.ActionId,
                                  spawnAction.EventName);
                }
                cTaken(spawnAction);
                cPop();
            }
        }
        else if (!cOnStream)
            spdlog::warn("Copy {:X}: the owner's graph state did not load, replaying its last action", aFormId);
        aWorld.remove<SpawnGraphStateComponent>(aEntity);
    }

    // A copy's graph is driven by its owner's stream alone: actions here are bookkeeping (death, knock-down, get-up,
    // actor state flags) plus starting a pair whose partner is this game's own actor (StartPair 32803).
    streams.SetPlayback(aFormId, aTick);
    const uint32_t cActorId = Utils::GetSessionIdByFormId(aFormId).value_or(0);
    const auto cBusyAt = [&](uint64_t aActionTick) {
        const Busy* cpBusy = aWorld.ctx().at<BusyService>().Get(cActorId, Payloads::Busy::kKillMove);
        return cpBusy && cpBusy->Starter == cActorId && cpBusy->Tick == aActionTick;
    };
    if (aAnimationComponent.RememberedKillMove && cBusyAt(aAnimationComponent.RememberedKillMove->Tick))
    {
        actions.push_front(std::move(*aAnimationComponent.RememberedKillMove));
        aAnimationComponent.RememberedKillMove.reset();
    }

    // Held for its owner's pair: once that action has played here, it may ask for its sync point.
    if (streams.Held(aFormId) &&
        std::ranges::none_of(actions, [&](const ActionEvent& acAction) { return !acAction.TargetEventName.empty() && acAction.Tick <= aTick; }))
        streams.PairPlayed(aFormId);

    const auto cTakeState = [&](const ActionEvent& acAction) {
        cPop();
        const auto cState = body.StateOf(aFormId);
        body.SetState(*cCopy, {ActorStateRules::FromSnapshot1(acAction.StateAfter1, cState.Flags1),
                                ActorStateRules::FromSnapshot2(acAction.StateAfter2, cState.Flags2)});
        cTaken(acAction);
    };

    while (!actions.empty() && actions.front().Tick <= aTick)
    {
        ActionEvent action = actions.front();
        TargetFromNetwork(action);
        switch (Classify(action, body.KindOf(action.ActionId)))
        {
        case DueAction::kDeath:
            if (!body.IsDead(aFormId))
            {
                spdlog::debug("Copy {:X} dies at its owner's death action {:X} '{}'", aFormId, action.ActionId, action.EventName);
                body.KillBesideGraph(*cCopy, action);
            }
            cTakeState(action);
            break;
        case DueAction::kGetUp:
            if (KnockReplay::StandsUp(body.KnockState(aFormId), true))
                body.StandUp(*cCopy);
            cTakeState(action);
            break;
        case DueAction::kKnock:
            if (!body.IsDead(aFormId) && KnockReplay::GoesDown(body.KnockState(aFormId), true))
            {
                spdlog::debug("Copy {:X}: down with its owner's ragdoll action", aFormId);
                aWorld.ctx().at<BodyService>().KnockDown(aFormId);
            }
            cTakeState(action);
            break;
        case DueAction::kPlain:
            cTakeState(action);
            break;
        case DueAction::kPair:
        {
            const uint32_t cPartnerId = action.TargetId;
            const bool cPartner = body.Exists(cPartnerId);
            const ReplayState::PairInput cIn{
                ReplayState::EntersKillMove(action.EventName),
                ReplayState::EntersKillMove(action.TargetEventName),
                cBusyAt(action.Tick),
                cPartner,
                cPartner && body.IsCopy(cPartnerId),
                cPartner && body.IsMount(cPartnerId),
                cPartner && body.InKillMove(cPartnerId),
                streams.OnStream(aFormId),
                body.GraphReady(aFormId),
            };
            switch (ReplayState::DecidePair(cIn))
            {
            case ReplayState::PairStep::kRemember:
                aAnimationComponent.RememberedKillMove = action;
                [[fallthrough]];
            case ReplayState::PairStep::kSkip:
                cPop();
                cTaken(action);
                break;
            case ReplayState::PairStep::kHoldStream:
                streams.HoldUntilPoint(aFormId, action.Tick);
                return;
            case ReplayState::PairStep::kWait:
                return;
            case ReplayState::PairStep::kYield:
                spdlog::debug("{:X}'s pair yields to {:X}'s '{}', the host's busy", cPartnerId, aFormId, action.EventName);
                if (const auto cOwn = cActors.Own(cPartnerId))
                    body.YieldPair(*cCopy, *cOwn);
                return;
            case ReplayState::PairStep::kStartPair:
                if (const auto cOwn = cActors.Own(cPartnerId); cOwn && body.StartPair(*cCopy, *cOwn, action))
                    cTaken(action);
                cPop();
                break;
            case ReplayState::PairStep::kEnterKillMove:
                body.EnterKillMove(aFormId, 0);
                body.EnterKillMove(cPartnerId, aFormId);
                [[fallthrough]];
            case ReplayState::PairStep::kTake:
                cTakeState(action);
                break;
            }
            break;
        }
        }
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

