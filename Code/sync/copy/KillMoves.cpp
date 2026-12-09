#include <copy/KillMoves.h>

#include <actorstate/ActorLeftKillMoveEvent.h>
#include <animation/ReplayState.h>
#include <copy/Holds/HoldService.h>
#include <core/DisconnectedEvent.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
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
    Listen<ActorLeftKillMoveEvent, &KillMoveService::OnLeftKillMove>(m_connections, aDispatcher, this);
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
        if (const auto cAttacker = Own(cMove->AttackerId); !cAttacker || !m_actorBridge.GetActorStateFields(cAttacker->FormId()).InKillMove)
        {
            spdlog::debug("Kill move of {:X} on {:X} granted after attacker left its clip: over", cMove->AttackerId, cMove->VictimId);
            break;
        }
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
    {
        // Try at once if the yielded clip already left; otherwise wait for ActorLeftKillMoveEvent.
        if (cAttacker && !m_actorBridge.GetActorStateFields(cAttacker->FormId()).InKillMove &&
            m_actorBridge.ActorPerformPlainly(*cAttacker, acMove.ActionId))
            spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", acMove.AttackerId, acMove.ActionId);
        else
            m_swings.push_back({acMove.AttackerId, acMove.ActionId});
    }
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

void KillMoveService::OnLeftKillMove(const ActorLeftKillMoveEvent& acEvent) noexcept
{
    for (auto it = m_moves.begin(); it != m_moves.end();)
    {
        if (it->AttackerId == acEvent.SessionId && it->Held.GetState() != Hold::State::kPending)
        {
            spdlog::debug("Kill move of {:X} on {:X} over", it->AttackerId, it->VictimId);
            it = Forget(it);
        }
        else
            ++it;
    }
    std::erase_if(m_swings, [this, cId = acEvent.SessionId](const PendingSwing& acSwing) {
        if (acSwing.AttackerId != cId)
            return false;
        if (const auto cAttacker = Own(cId); cAttacker && m_actorBridge.ActorPerformPlainly(*cAttacker, acSwing.ActionId))
            spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", cId, acSwing.ActionId);
        return true;
    });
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

void KillMoveService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    while (!m_moves.empty())
        Forget(m_moves.begin());
    m_swings.clear();
}
