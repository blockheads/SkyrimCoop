#include <copy/KillMoves.h>

#include <animation/ReplayState.h>
#include <copy/Holds/HoldService.h>
#include <core/DisconnectedEvent.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <core/UpdateEvent.h>
#include <core/World.h>
#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <Values/ActionEvent.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
{
    Listen<ActionEvent, &KillMoveService::OnAction>(m_connections, aDispatcher, this);
    Listen<HoldEvent, &KillMoveService::OnHold>(m_connections, aDispatcher, this);
    Listen<CopyKilledByClipEvent, &KillMoveService::OnClipKill>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &KillMoveService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &KillMoveService::OnDisconnected>(m_connections, aDispatcher, this);
}

// An accepted action of this game's own actor with a target event: 32803 started a pair (38949). A kill move on an
// actor of another game asks for its hold at once; the pair plays on meanwhile.
void KillMoveService::OnAction(const ActionEvent& acAction) noexcept
{
    if (acAction.TargetEventName.empty() || !ReplayState::EntersKillMove(acAction.EventName))
        return;
    const auto cAttackerId = Utils::GetSessionIdByFormId(acAction.ActorId);
    const auto cVictimId = Utils::GetSessionIdByFormId(acAction.TargetId);
    if (!cAttackerId || !cVictimId)
        return;
    const auto cAttacker = Own(*cAttackerId);
    // Mine on a copy that is here: both mine needs no hold, and a victim gone since the action has none to make.
    if (!cAttacker || !Copy(*cVictimId))
        return;
    // A second swing in a pair that runs: its move is kept already.
    if (std::ranges::any_of(m_moves, [&](const KillMove& acMove) { return acMove.AttackerId == *cAttackerId && acMove.VictimId == *cVictimId; }))
        return;
    auto hold = m_world.ctx().at<HoldService>().Ask(Payloads::Hold::kKillMove, *cAttacker, acAction.Tick,
                                                    {{.ActorId = *cAttackerId, .Take = false}, {.ActorId = *cVictimId, .Take = false}});
    // None (no session): nothing to follow.
    if (hold.GetState() != Hold::State::kEnded)
        m_moves.push_back({.Held = std::move(hold), .AttackerId = *cAttackerId, .VictimId = *cVictimId, .ActionId = acAction.ActionId});
}

void KillMoveService::OnHold(const HoldEvent& acEvent) noexcept
{
    const auto cMove = std::ranges::find_if(m_moves, [&](const KillMove& acMove) { return acMove.Held.Is(acEvent.Heard); });
    if (cMove == m_moves.end())
        return;
    switch (acEvent.State)
    {
    case HoldEvent::Outcome::kGranted:
        if (const auto cCopy = Copy(cMove->VictimId))
        {
            m_actorBridge.CopyDiesByItsClip(*cCopy, true);
            spdlog::debug("Kill move of {:X} on {:X} granted", cMove->AttackerId, cMove->VictimId);
        }
        else
            spdlog::debug("Kill move of {:X} on {:X} granted, but victim's copy is not here", cMove->AttackerId, cMove->VictimId);
        return;
    case HoldEvent::Outcome::kRefused:
        Refused(*cMove);
        break;
    case HoldEvent::Outcome::kEnded: // the host ended it: a member gone
        spdlog::debug("Kill move of {:X} on {:X} over (host ended hold)", cMove->AttackerId, cMove->VictimId);
        break;
    }
    Forget(cMove);
}

// The pair ends here. A victim that cannot pair gets the engine's own fallback, a plain swing (42350); a dead one
// nothing; one in another hold (crossed kill moves), its blow dropped.
void KillMoveService::Refused(const KillMove& acMove) noexcept
{
    spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", acMove.AttackerId, acMove.VictimId, acMove.Held.Refusal());
    const auto cAttacker = Own(acMove.AttackerId);
    const auto cVictim = Copy(acMove.VictimId);
    if (cAttacker && cVictim)
        m_actorBridge.ActorYieldPair(*cAttacker, cVictim->FormId());
    if (acMove.Held.Refusal() == Payloads::Hold::kCannotTake && (!cVictim || !m_actorBridge.IsActorDead(cVictim->FormId())))
        m_swings.Add(acMove.AttackerId, acMove.ActionId, m_world.GetTick());
}

// A held move's victim's copy died by its clip here: that is its death on every game, and its ragdoll this game's.
void KillMoveService::OnClipKill(const CopyKilledByClipEvent& acEvent) noexcept
{
    const auto cVictimId = Utils::GetSessionIdByFormId(acEvent.FormId);
    if (!cVictimId)
        return;
    const auto cMove = std::ranges::find_if(m_moves, [&](const KillMove& acMove) {
        return acMove.Held.GetState() == Hold::State::kHeld && acMove.VictimId == *cVictimId;
    });
    if (cMove == m_moves.end())
        return;
    spdlog::debug("Kill move of {:X} on {:X}: blow reported", cMove->AttackerId, cMove->VictimId);
    ActorKillRequest request;
    request.Id = cMove->VictimId;
    request.KillerId = cMove->AttackerId;
    m_world.GetTransport().Send(request);
    m_world.ctx().at<BodyService>().TakeRagdoll(cMove->VictimId, m_world.GetTick());
}

void KillMoveService::OnUpdate(const UpdateEvent&) noexcept
{
    // An answered move is over once its attacker left its clip (the engine has no event for it): its hold is let go.
    for (auto it = m_moves.begin(); it != m_moves.end();)
    {
        if (it->Held.GetState() == Hold::State::kPending)
        {
            ++it;
            continue;
        }
        const auto cAttacker = Own(it->AttackerId);
        const auto cActor = cAttacker ? m_actorBridge.GetActorStateFields(cAttacker->FormId()) : ActorStateFields{};
        if (cActor.InKillMove || cActor.InPair)
        {
            ++it;
            continue;
        }
        spdlog::debug("Kill move of {:X} on {:X} over", it->AttackerId, it->VictimId);
        it = Forget(it);
    }
    m_swings.Run([this](const PlainSwings::Swing& acSwing) { return RunSwing(acSwing); });
}

std::vector<KillMove>::iterator KillMoveService::Forget(std::vector<KillMove>::iterator aMove) noexcept
{
    if (const auto cCopy = Copy(aMove->VictimId))
        m_actorBridge.CopyDiesByItsClip(*cCopy, false);
    return m_moves.erase(aMove);
}

std::optional<OwnedActor> KillMoveService::Own(uint32_t aSessionId) const noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aSessionId);
    return cFormId ? m_actorBridge.Own(cFormId) : std::nullopt;
}

std::optional<CopyActor> KillMoveService::Copy(uint32_t aSessionId) const noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aSessionId);
    return cFormId ? m_actorBridge.Copy(cFormId) : std::nullopt;
}

bool KillMoveService::RunSwing(const PlainSwings::Swing& acSwing) noexcept
{
    const auto cActor = Own(acSwing.AttackerId);
    const auto cState = cActor ? m_actorBridge.GetActorStateFields(cActor->FormId()) : ActorStateFields{};
    switch (PlainSwings::Next(acSwing, m_world.GetTick(), cActor.has_value(), cState.InPair || cState.InKillMove))
    {
    case PlainSwings::Step::kWait:
        return false;
    case PlainSwings::Step::kGiveUp:
        spdlog::info("Kill move refused: {:X} never swung plainly (in pair {}, in kill move {})", acSwing.AttackerId, cState.InPair, cState.InKillMove);
        return true;
    case PlainSwings::Step::kSwing:
        if (!cActor || !m_actorBridge.ActorPerformPlainly(*cActor, acSwing.ActionId)) // Next saw it here
            return false;
        spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", acSwing.AttackerId, acSwing.ActionId);
        return true;
    }
    return true;
}

void KillMoveService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    while (!m_moves.empty())
        Forget(m_moves.begin());
    m_swings.Clear();
}
