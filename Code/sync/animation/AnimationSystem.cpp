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
bool IsDying(const ActionEvent& acAction) noexcept
{
    return DeathActions::IsDying(acAction.State1);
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
    const auto cHoldOf = [&](bool aKillMove, uint64_t aActionTick) {
        if (!aKillMove)
            return ReplayState::HoldAnswer::kNotNeeded;
        return cBusyAt(aActionTick) ? ReplayState::HoldAnswer::kHeld : ReplayState::HoldAnswer::kRefused;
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

    while (!actions.empty() && actions.front().Tick <= aTick)
    {
        ActionEvent action = actions.front();
        if (IsDying(action) && !body.IsDead(aFormId))
        {
            spdlog::debug("Copy {:X} dies at its owner's death action {:X} '{}'", aFormId, action.ActionId, action.EventName);
            body.KillBesideGraph(*cCopy, action);
        }
        TargetFromNetwork(action);
        if (!action.TargetEventName.empty())
        {
            const uint32_t cPartnerId = action.TargetId;
            const bool cPartner = body.Exists(cPartnerId);
            const bool cKillMove = ReplayState::EntersKillMove(action.EventName);
            const bool cPartnerCopy = cPartner && body.IsCopy(cPartnerId);
            if (ReplayState::HalfLeftToPair(action.TargetEventName, cPartner))
            {
                spdlog::debug("Copy {:X}: its half '{}' of {:X}'s kill move left to that pair", aFormId, action.EventName, cPartnerId);
                cPop();
                cTaken(action);
                continue;
            }
            const auto cHold = cHoldOf(cKillMove, action.Tick);
            if (cHold == ReplayState::HoldAnswer::kRefused)
            {
                if (cKillMove)
                    aAnimationComponent.RememberedKillMove = action;
                cPop();
                cTaken(action);
                continue;
            }
            const bool cLocalPartner = cPartner && ReplayState::PairsHere(cPartnerCopy, body.IsMount(cPartnerId));
            if (cLocalPartner)
            {
                if (streams.OnStream(aFormId))
                {
                    streams.HoldUntilPoint(aFormId, action.Tick);
                    return;
                }
                if (!body.GraphReady(aFormId))
                    return;
                const auto cOutcome = ReplayState::SettlePairedReplay(body.InKillMove(cPartnerId), cHold);
                if (cOutcome == ReplayState::PairOutcome::kYield)
                {
                    spdlog::debug("{:X}'s pair yields to {:X}'s '{}', the host's busy", cPartnerId, aFormId, action.EventName);
                    if (const auto cOwn = cActors.Own(cPartnerId))
                        body.YieldPair(*cCopy, *cOwn);
                    else
                        spdlog::debug("{:X} is not this game's actor: its pair with {:X} not yielded", cPartnerId, aFormId);
                    return; // the action stays first: played once the clips have left
                }
                if (cOutcome == ReplayState::PairOutcome::kSkip)
                {
                    spdlog::debug("Copy {:X}: paired action {:X} '{}' not played on {:X} (refused, or in a pair)", aFormId, action.ActionId,
                                  action.EventName, cPartnerId);
                    cPop();
                    cTaken(action);
                    continue;
                }
                if (const auto cOwn = cActors.Own(cPartnerId))
                {
                    if (body.StartPair(*cCopy, *cOwn, action))
                        cTaken(action);
                    else
                        spdlog::debug("Copy {:X} refused paired action {:X} '{}'", aFormId, action.ActionId, action.EventName);
                }
                cPop();
                continue;
            }
            // What playing the action does beside the graph (39004): both in the kill move, the victim's killer.
            if (cKillMove && cPartner)
            {
                body.EnterKillMove(aFormId, 0);
                body.EnterKillMove(cPartnerId, aFormId);
            }
        }
        cPop();
        const auto cKind = body.KindOf(action.ActionId);
        if (KnockReplay::StandsUp(body.KnockState(aFormId), cKind == IAnimationBody::Action::kGetUp))
            body.StandUp(*cCopy);
        if (!body.IsDead(aFormId) && KnockReplay::GoesDown(body.KnockState(aFormId), cKind == IAnimationBody::Action::kRagdoll))
        {
            spdlog::debug("Copy {:X}: down with its owner's ragdoll action", aFormId);
            aWorld.ctx().at<BodyService>().KnockDown(aFormId);
        }
        const auto cState = body.StateOf(aFormId);
        body.SetState(*cCopy, {ActorStateRules::FromSnapshot1(action.StateAfter1, cState.Flags1),
                                ActorStateRules::FromSnapshot2(action.StateAfter2, cState.Flags2)});
        cTaken(action);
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

